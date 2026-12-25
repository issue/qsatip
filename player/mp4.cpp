// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "mp4.h"

#include "source.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

#include <cerrno>
#include <cmath>

#ifdef _WIN32
#include <io.h>
#include <sys/stat.h>
#include <fcntl.h>
#endif

namespace player {
namespace {

int writeFd(int fd, const uint8_t *data, int size)
{
#ifdef _WIN32
    return ::_write(fd, data, unsigned(size));
#else
    return int(::write(fd, data, size_t(size)));
#endif
}

int64_t seekFd(int fd, int64_t offset, int whence)
{
#ifdef _WIN32
    return ::_lseeki64(fd, offset, whence);
#else
    return ::lseek(fd, offset, whence);
#endif
}

int readInput(void *opaque, uint8_t *data, int size)
{
    const int n = static_cast<FileSource *>(opaque)->read(data, size, 0);
    return n > 0 ? n : AVERROR_EOF;
}

int64_t seekInput(void *opaque, int64_t offset, int whence)
{
    auto *source = static_cast<FileSource *>(opaque);
    if (whence & AVSEEK_SIZE)
        return source->size();
    whence &= ~AVSEEK_FORCE;
    if (whence == SEEK_CUR)
        offset += source->position();
    else if (whence == SEEK_END)
        offset += source->size();
    source->seek(offset);
    return source->position();
}

struct Output
{
    int fd;
    int error = 0;
};

int writeOutput(void *opaque, const uint8_t *data, int size)
{
    auto *out = static_cast<Output *>(opaque);
    for (int done = 0; done < size;) {
        const int n = writeFd(out->fd, data + done, size - done);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            out->error = n < 0 ? errno : ENOSPC;
            return AVERROR(out->error);
        }
        done += n;
    }
    return size;
}

int64_t seekOutput(void *opaque, int64_t offset, int whence)
{
    if (whence & AVSEEK_SIZE)
        return -1;
    return seekFd(static_cast<Output *>(opaque)->fd, offset, whence & ~AVSEEK_FORCE);
}

AVIOContext *makeIo(void *opaque, bool writing)
{
    constexpr int size = 256 * 1024;
    auto *buffer = static_cast<unsigned char *>(av_malloc(size));
    return writing ? avio_alloc_context(buffer, size, 1, opaque, nullptr, writeOutput, seekOutput)
                   : avio_alloc_context(buffer, size, 0, opaque, readInput, nullptr, seekInput);
}

void freeIo(AVIOContext *&io)
{
    if (io)
        av_freep(&io->buffer);
    avio_context_free(&io);
}

// Converts one sound track to AAC, on a thread of its own: that takes most
// of the time, and many channels have several tracks.
class SoundTrack
{
public:
    ~SoundTrack()
    {
        stop();
        for (Item &item : m_queue)
            av_packet_free(&item.packet);
        avcodec_free_context(&m_decoder);
        avcodec_free_context(&m_encoder);
        swr_free(&m_resampler);
        av_audio_fifo_free(m_fifo);
        av_channel_layout_uninit(&m_inLayout);
        av_frame_free(&m_frame);
        av_packet_free(&m_packet);
    }

    // outputMutex guards output, which all tracks write to.
    bool open(const AVStream *in, AVFormatContext *output, AVStream *out, std::mutex *outputMutex)
    {
        const AVCodec *decoder = avcodec_find_decoder(in->codecpar->codec_id);
        const AVCodec *encoder = avcodec_find_encoder(AV_CODEC_ID_AAC);
        if (!decoder || !encoder)
            return false;
        m_decoder = avcodec_alloc_context3(decoder);
        avcodec_parameters_to_context(m_decoder, in->codecpar);
        m_decoder->pkt_timebase = in->time_base;
        if (avcodec_open2(m_decoder, decoder, nullptr) < 0)
            return false;
        m_encoder = avcodec_alloc_context3(encoder);
        const int channels = std::min(in->codecpar->ch_layout.nb_channels, 6);
        av_channel_layout_default(&m_encoder->ch_layout, channels);
        m_encoder->sample_rate = in->codecpar->sample_rate;
        m_encoder->sample_fmt = AV_SAMPLE_FMT_FLTP;
        m_encoder->bit_rate = channels > 2 ? 384000 : 96000 * channels;
        m_encoder->time_base = {1, m_encoder->sample_rate};
        // Three times as fast, and good enough at this rate.
        av_opt_set(m_encoder->priv_data, "aac_coder", "fast", 0);
        if (output->oformat->flags & AVFMT_GLOBALHEADER)
            m_encoder->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        if (avcodec_open2(m_encoder, encoder, nullptr) < 0)
            return false;
        avcodec_parameters_from_context(out->codecpar, m_encoder);
        out->time_base = m_encoder->time_base;
        m_output = output;
        m_outputMutex = outputMutex;
        m_out = out;
        m_fifo = av_audio_fifo_alloc(AV_SAMPLE_FMT_FLTP, channels, m_encoder->sample_rate);
        m_frame = av_frame_alloc();
        m_packet = av_packet_alloc();
        return m_fifo && m_frame && m_packet;
    }

    // seconds: where the packet belongs in the file.
    int add(const AVPacket *packet, double seconds)
    {
        std::unique_lock lock(m_mutex);
        if (!m_thread.joinable())
            m_thread = std::thread([this] { work(); });
        m_changed.wait(lock, [this] { return m_queue.size() < 200 || m_result < 0; });
        if (m_result >= 0) {
            m_queue.push_back({av_packet_clone(packet), seconds});
            m_changed.notify_all();
        }
        return m_result;
    }

    // Waits until all of it is written.
    int finish()
    {
        {
            std::lock_guard lock(m_mutex);
            m_ended = true;
            m_changed.notify_all();
        }
        if (m_thread.joinable())
            m_thread.join();
        return m_result;
    }

private:
    struct Item
    {
        AVPacket *packet;
        double seconds;
    };

    void stop()
    {
        {
            std::lock_guard lock(m_mutex);
            m_stopped = true;
            m_changed.notify_all();
        }
        if (m_thread.joinable())
            m_thread.join();
    }

    void work()
    {
        std::unique_lock lock(m_mutex);
        while (m_result >= 0) {
            m_changed.wait(lock, [this] { return m_stopped || m_ended || !m_queue.empty(); });
            if (m_stopped)
                return;
            const bool last = m_queue.empty();
            Item item{nullptr, NAN};
            if (!last) {
                item = m_queue.front();
                m_queue.pop_front();
                m_changed.notify_all();
            }
            lock.unlock();
            const int result = last || item.packet ? write(item.packet, item.seconds) : AVERROR(ENOMEM);
            av_packet_free(&item.packet);
            lock.lock();
            if (result < 0) {
                m_result = result;
                m_changed.notify_all();
            }
            if (last)
                return;
        }
    }

    // A null packet ends the track.
    int write(const AVPacket *packet, double seconds)
    {
        // Broken packets are skipped.
        if (avcodec_send_packet(m_decoder, packet) < 0 && packet)
            return 0;
        while (avcodec_receive_frame(m_decoder, m_frame) >= 0) {
            const int result = addFrame(seconds);
            av_frame_unref(m_frame);
            if (result < 0)
                return result;
            seconds = NAN;
        }
        if (const int result = encode(!packet); result < 0 || packet)
            return result;
        avcodec_send_frame(m_encoder, nullptr);
        return drain();
    }

    int addFrame(double seconds)
    {
        const int rate = m_encoder->sample_rate;
        const int channels = m_encoder->ch_layout.nb_channels;
        if (!m_resampler || m_frame->format != m_inFormat || m_frame->sample_rate != m_inRate
            || av_channel_layout_compare(&m_frame->ch_layout, &m_inLayout) != 0) {
            swr_free(&m_resampler);
            m_inFormat = m_frame->format;
            m_inRate = m_frame->sample_rate;
            av_channel_layout_copy(&m_inLayout, &m_frame->ch_layout);
            if (swr_alloc_set_opts2(&m_resampler, &m_encoder->ch_layout, AV_SAMPLE_FMT_FLTP, rate, &m_inLayout,
                                    AVSampleFormat(m_inFormat), m_inRate, 0, nullptr) < 0
                || swr_init(m_resampler) < 0) {
                swr_free(&m_resampler);
                return 0;
            }
        }
        // Silence where sound is missing, so that it stays with the picture.
        if (!std::isnan(seconds)) {
            const int64_t missing = std::llround(seconds * rate) - m_added;
            if (missing < -rate / 25)
                return 0;
            if (missing > (m_added ? rate / 25 : 0)) {
                if (const int result = addSilence(missing); result < 0)
                    return result;
            }
        }
        const int room = swr_get_out_samples(m_resampler, m_frame->nb_samples);
        uint8_t **data = nullptr;
        if (av_samples_alloc_array_and_samples(&data, nullptr, channels, std::max(room, 1), AV_SAMPLE_FMT_FLTP, 0) < 0)
            return AVERROR(ENOMEM);
        const int n = swr_convert(m_resampler, data, room, const_cast<const uint8_t **>(m_frame->extended_data),
                                  m_frame->nb_samples);
        if (n > 0) {
            av_audio_fifo_write(m_fifo, reinterpret_cast<void **>(data), n);
            m_added += n;
        }
        av_freep(&data[0]);
        av_freep(&data);
        return 0;
    }

    int addSilence(int64_t samples)
    {
        const int channels = m_encoder->ch_layout.nb_channels;
        uint8_t **data = nullptr;
        constexpr int block = 4096;
        if (av_samples_alloc_array_and_samples(&data, nullptr, channels, block, AV_SAMPLE_FMT_FLTP, 0) < 0)
            return AVERROR(ENOMEM);
        av_samples_set_silence(data, 0, block, channels, AV_SAMPLE_FMT_FLTP);
        int result = 0;
        while (samples > 0 && result >= 0) {
            const int n = int(std::min<int64_t>(samples, block));
            av_audio_fifo_write(m_fifo, reinterpret_cast<void **>(data), n);
            m_added += n;
            samples -= n;
            result = encode(false);
        }
        av_freep(&data[0]);
        av_freep(&data);
        return result;
    }

    int encode(bool all)
    {
        const int size = m_encoder->frame_size;
        while (av_audio_fifo_size(m_fifo) >= (all ? 1 : size)) {
            AVFrame *frame = av_frame_alloc();
            frame->nb_samples = std::min(size, av_audio_fifo_size(m_fifo));
            frame->format = AV_SAMPLE_FMT_FLTP;
            frame->sample_rate = m_encoder->sample_rate;
            av_channel_layout_copy(&frame->ch_layout, &m_encoder->ch_layout);
            int result = av_frame_get_buffer(frame, 0);
            if (result >= 0) {
                av_audio_fifo_read(m_fifo, reinterpret_cast<void **>(frame->data), frame->nb_samples);
                frame->pts = m_encoded;
                m_encoded += frame->nb_samples;
                result = avcodec_send_frame(m_encoder, frame);
            }
            av_frame_free(&frame);
            if (result < 0)
                return result;
            if (result = drain(); result < 0)
                return result;
        }
        return 0;
    }

    int drain()
    {
        while (avcodec_receive_packet(m_encoder, m_packet) >= 0) {
            av_packet_rescale_ts(m_packet, m_encoder->time_base, m_out->time_base);
            m_packet->stream_index = m_out->index;
            std::lock_guard lock(*m_outputMutex);
            if (const int result = av_interleaved_write_frame(m_output, m_packet); result < 0)
                return result;
        }
        return 0;
    }

    AVCodecContext *m_decoder = nullptr;
    AVCodecContext *m_encoder = nullptr;
    SwrContext *m_resampler = nullptr;
    AVAudioFifo *m_fifo = nullptr;
    AVFrame *m_frame = nullptr;
    AVPacket *m_packet = nullptr;
    AVFormatContext *m_output = nullptr;
    AVStream *m_out = nullptr;
    int m_inFormat = -1;
    int m_inRate = 0;
    AVChannelLayout m_inLayout = {};
    int64_t m_added = 0;
    int64_t m_encoded = 0;

    std::mutex *m_outputMutex = nullptr;
    std::thread m_thread;
    std::mutex m_mutex; // for the members below
    std::condition_variable m_changed;
    std::deque<Item> m_queue;
    bool m_ended = false;
    bool m_stopped = false;
    int m_result = 0;
};

struct Track
{
    AVStream *out = nullptr;
    std::unique_ptr<SoundTrack> sound; // to convert it
    int64_t last = AV_NOPTS_VALUE; // dts in the file
};

class Writer
{
public:
    ~Writer()
    {
        // Their threads write to m_out.
        m_tracks.clear();
        av_packet_free(&m_packet);
        avformat_close_input(&m_in);
        freeIo(m_inIo);
        avformat_free_context(m_out);
        freeIo(m_outIo);
    }

    Mp4Result run(const std::string &recording, int fd, const std::string &title,
                  const std::function<bool(double)> &progress)
    {
        FileSource source(recording, false);
        if (!source.isOpen())
            return Mp4Result::Failed;
        Output output{fd};
        const Mp4Result result = write(source, output, title, progress);
        if (output.error == ENOSPC)
            return Mp4Result::NoSpace;
        if (output.error == EFBIG)
            return Mp4Result::TooLarge;
        return output.error ? Mp4Result::Failed : result;
    }

private:
    Mp4Result write(FileSource &source, Output &output, const std::string &title,
                    const std::function<bool(double)> &progress)
    {
        m_inIo = makeIo(&source, false);
        m_in = avformat_alloc_context();
        m_in->pb = m_inIo;
        m_in->flags |= AVFMT_FLAG_CUSTOM_IO;
        m_in->probesize = 20'000'000;
        if (avformat_open_input(&m_in, nullptr, av_find_input_format("mpegts"), nullptr) < 0
            || avformat_find_stream_info(m_in, nullptr) < 0)
            return Mp4Result::Failed;
        const int video = av_find_best_stream(m_in, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
        if (video < 0)
            return Mp4Result::Unsupported;
        const AVCodecID codec = m_in->streams[video]->codecpar->codec_id;
        if (codec != AV_CODEC_ID_H264 && codec != AV_CODEC_ID_HEVC)
            return Mp4Result::Unsupported;

        m_outIo = makeIo(&output, true);
        if (avformat_alloc_output_context2(&m_out, nullptr, "mp4", nullptr) < 0)
            return Mp4Result::Failed;
        m_out->pb = m_outIo;
        m_out->flags |= AVFMT_FLAG_CUSTOM_IO;
        av_dict_set(&m_out->metadata, "title", title.c_str(), 0);
        m_tracks.resize(m_in->nb_streams);
        if (!addTrack(video))
            return Mp4Result::Failed;
        for (unsigned i = 0; i < m_in->nb_streams; ++i) {
            const AVCodecParameters *par = m_in->streams[i]->codecpar;
            if (par->codec_type == AVMEDIA_TYPE_AUDIO && par->sample_rate > 0 && par->ch_layout.nb_channels > 0
                && !addTrack(int(i)))
                return Mp4Result::Failed;
        }
        if (avformat_write_header(m_out, nullptr) < 0)
            return Mp4Result::Failed;

        m_packet = av_packet_alloc();
        const double size = double(std::max<int64_t>(source.size(), 1));
        int count = 0;
        while (av_read_frame(m_in, m_packet) >= 0) {
            if (++count % 256 == 0 && !progress(double(source.position()) / size))
                return Mp4Result::Stopped;
            const int result = add(video);
            av_packet_unref(m_packet);
            if (result < 0)
                return Mp4Result::Failed;
        }
        if (!m_started)
            return Mp4Result::Failed;
        for (Track &track : m_tracks) {
            if (track.sound && track.sound->finish() < 0)
                return Mp4Result::Failed;
        }
        if (av_write_trailer(m_out) < 0)
            return Mp4Result::Failed;
        avio_flush(m_outIo);
        return m_outIo->error < 0 ? Mp4Result::Failed : Mp4Result::Done;
    }

    bool addTrack(int index)
    {
        const AVStream *in = m_in->streams[index];
        Track &track = m_tracks[size_t(index)];
        track.out = avformat_new_stream(m_out, nullptr);
        if (!track.out)
            return false;
        if (const AVDictionaryEntry *language = av_dict_get(in->metadata, "language", nullptr, 0))
            av_dict_set(&track.out->metadata, "language", language->value, 0);
        if (in->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && in->codecpar->codec_id != AV_CODEC_ID_AAC) {
            track.sound = std::make_unique<SoundTrack>();
            return track.sound->open(in, m_out, track.out, &m_outputMutex);
        }
        if (avcodec_parameters_copy(track.out->codecpar, in->codecpar) < 0)
            return false;
        // The name Apple's players want for H.265.
        track.out->codecpar->codec_tag = in->codecpar->codec_id == AV_CODEC_ID_HEVC ? MKTAG('h', 'v', 'c', '1') : 0;
        track.out->sample_aspect_ratio = in->codecpar->sample_aspect_ratio;
        track.out->time_base = in->time_base;
        return true;
    }

    int add(int video)
    {
        if (size_t(m_packet->stream_index) >= m_tracks.size())
            return 0;
        Track &track = m_tracks[size_t(m_packet->stream_index)];
        if (!track.out)
            return 0;
        const AVRational tb = m_in->streams[m_packet->stream_index]->time_base;
        const bool picture = m_packet->stream_index == video;
        if (m_packet->dts == AV_NOPTS_VALUE)
            m_packet->dts = m_packet->pts;
        if (m_packet->dts == AV_NOPTS_VALUE)
            return 0;
        const double at = double(m_packet->dts) * av_q2d(tb);
        if (picture) {
            if (!m_started) {
                if (!(m_packet->flags & AV_PKT_FLAG_KEY))
                    return 0;
                m_started = true;
                m_offset = at;
            } else if (at < m_lastVideo - 1 || at > m_lastVideo + 10) {
                // The clock jumped, or the reception was gone: go on right after.
                m_offset += at - m_lastVideo - 0.04;
            }
            m_lastVideo = at;
        } else if (!m_started || at < m_offset || std::abs(at - m_lastVideo) > 5) {
            return 0;
        }
        if (track.sound) {
            const int64_t pts = m_packet->pts == AV_NOPTS_VALUE ? m_packet->dts : m_packet->pts;
            return track.sound->add(m_packet, double(pts) * av_q2d(tb) - m_offset);
        }
        const int64_t offset = std::llround(m_offset / av_q2d(tb));
        m_packet->dts -= offset;
        if (m_packet->pts != AV_NOPTS_VALUE)
            m_packet->pts -= offset;
        av_packet_rescale_ts(m_packet, tb, track.out->time_base);
        if (track.last != AV_NOPTS_VALUE && m_packet->dts <= track.last)
            m_packet->dts = track.last + 1;
        if (m_packet->pts == AV_NOPTS_VALUE || m_packet->pts < m_packet->dts)
            m_packet->pts = m_packet->dts;
        track.last = m_packet->dts;
        m_packet->stream_index = track.out->index;
        m_packet->pos = -1;
        std::lock_guard lock(m_outputMutex);
        return av_interleaved_write_frame(m_out, m_packet);
    }

    AVIOContext *m_inIo = nullptr;
    AVIOContext *m_outIo = nullptr;
    AVFormatContext *m_in = nullptr;
    AVFormatContext *m_out = nullptr;
    AVPacket *m_packet = nullptr;
    std::mutex m_outputMutex;
    std::vector<Track> m_tracks;
    bool m_started = false;
    double m_offset = 0; // time in the recording at the file's start
    double m_lastVideo = 0;
};

}

Mp4Result writeMp4(const std::string &recording, int fd, const std::string &title,
                   const std::function<bool(double)> &progress)
{
    return Writer().run(recording, fd, title, progress);
}

Mp4Result writeMp4(const std::string &recording, const std::string &target, const std::string &title,
                   const std::function<bool(double)> &progress)
{
#ifdef _WIN32
    const int n = MultiByteToWideChar(CP_UTF8, 0, target.c_str(), -1, nullptr, 0);
    std::wstring wide(size_t(n > 0 ? n : 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, target.c_str(), -1, wide.data(), n);
    const int fd = ::_wopen(wide.c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
#else
    const int fd = ::open(target.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
#endif
    if (fd < 0)
        return errno == ENOSPC ? Mp4Result::NoSpace : Mp4Result::Failed;
    Mp4Result result = writeMp4(recording, fd, title, progress);
#ifdef _WIN32
    if (::_close(fd) != 0 && result == Mp4Result::Done)
        result = Mp4Result::Failed;
    if (result != Mp4Result::Done)
        ::_wremove(wide.c_str());
#else
    if (::close(fd) != 0 && result == Mp4Result::Done)
        result = Mp4Result::Failed;
    if (result != Mp4Result::Done)
        ::unlink(target.c_str());
#endif
    return result;
}

}
