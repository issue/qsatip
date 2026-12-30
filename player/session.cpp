// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "session.h"

extern "C" {
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavutil/avstring.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
}

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <deque>

namespace player {

namespace {

// How much is queued before the clock starts, against network jitter.
constexpr double Preroll = 0.5;
// And this much, when the sound for it doesn't come.
constexpr double LongPreroll = 1.5;
// A jump in the timestamps larger than this starts the clock over.
constexpr double MaxJump = 3.0;
// A picture this late is dropped.
constexpr double Late = 0.1;
// Pictures queued. In a stream the pictures come well ahead of their sound,
// so while the sound runs low the queue may grow, up to that many seconds.
constexpr size_t MaxPictures = 16;
constexpr double MaxPictureSpan = 2.0;
constexpr double LowSound = 0.3;
constexpr double MaxSound = 1.0;
// Packets the system decoder hasn't taken yet: their sound comes later in
// the stream.
constexpr double MaxPending = 4.0;
// The system decoder holds this many pictures before the clock starts.
constexpr size_t HardwarePreroll = 4;
// A system decoder taking packets and giving nothing back this long has
// given up.
constexpr double Stalled = 3.0;

void (*logger)(const char *) = nullptr;

double seconds(int64_t ts, AVRational tb)
{
    return double(ts) * av_q2d(tb);
}

// ISO 639-2 has two codes for some languages; DVB uses either.
std::string languageOf(const AVStream *st)
{
    const AVDictionaryEntry *tag = av_dict_get(st->metadata, "language", nullptr, 0);
    // "nar" marks narration, not a language.
    if (!tag || strlen(tag->value) != 3 || av_strcasecmp(tag->value, "nar") == 0)
        return {};
    std::string code = tag->value;
    for (char &c : code)
        c = char(av_tolower(c));
    static const char *const pairs[][2] = {
        {"ger", "deu"}, {"fre", "fra"}, {"dut", "nld"}, {"cze", "ces"}, {"gre", "ell"}, {"chi", "zho"},
        {"per", "fas"}, {"rum", "ron"}, {"slo", "slk"}, {"alb", "sqi"}, {"arm", "hye"}, {"baq", "eus"},
        {"bur", "mya"}, {"geo", "kat"}, {"ice", "isl"}, {"mac", "mkd"}, {"mao", "mri"}, {"may", "msa"},
        {"wel", "cym"}, {"tib", "bod"},
    };
    for (const auto &pair : pairs) {
        if (code == pair[0])
            return pair[1];
    }
    return code;
}

// An audio description for the blind, rather than the programme's sound.
bool describes(const AVStream *st)
{
    if (st->disposition & AV_DISPOSITION_VISUAL_IMPAIRED)
        return true;
    const AVDictionaryEntry *tag = av_dict_get(st->metadata, "language", nullptr, 0);
    return tag && av_strcasecmp(tag->value, "nar") == 0;
}

std::string soundName(const AVStream *st)
{
    std::string name;
    switch (st->codecpar->codec_id) {
    case AV_CODEC_ID_AC3:
        name = "Dolby Digital";
        break;
    case AV_CODEC_ID_EAC3:
        name = "Dolby Digital Plus";
        break;
    case AV_CODEC_ID_AAC:
    case AV_CODEC_ID_AAC_LATM:
        name = "AAC";
        break;
    case AV_CODEC_ID_MP2:
    case AV_CODEC_ID_MP3:
        name = "MPEG";
        break;
    default:
        return {};
    }
    if (st->codecpar->ch_layout.nb_channels >= 6)
        name += " 5.1";
    return name;
}

const char *videoName(AVCodecID id)
{
    switch (id) {
    case AV_CODEC_ID_MPEG2VIDEO:
        return "MPEG-2";
    case AV_CODEC_ID_H264:
        return "H.264";
    case AV_CODEC_ID_HEVC:
        return "HEVC";
    default:
        return avcodec_get_name(id);
    }
}

std::string videoInfo(int width, int height, AVCodecID codec, int transfer)
{
    std::string info = std::to_string(width) + "\u00d7" + std::to_string(height) + " " + videoName(codec);
    if (transfer == AVCOL_TRC_SMPTE2084)
        info += " HDR10";
    else if (transfer == AVCOL_TRC_ARIB_STD_B67)
        info += " HLG";
    return info;
}

constexpr int trackId(int stream, int page)
{
    return stream << 16 | page;
}

std::string firstLanguage(const AVStream *st, size_t n = 0)
{
    const AVDictionaryEntry *tag = av_dict_get(st->metadata, "language", nullptr, 0);
    if (!tag)
        return {};
    std::string all = tag->value;
    size_t start = 0;
    for (size_t i = 0; i < n; ++i) {
        start = all.find(',', start);
        if (start == std::string::npos)
            return {};
        ++start;
    }
    const std::string code = all.substr(start, all.find(',', start) - start);
    return code.size() == 3 ? code : std::string();
}

// DVB subtitles: palette bitmaps on a canvas that covers the picture.
Subtitle dvbBitmap(const AVSubtitle &sub, int width, int height)
{
    Subtitle out;
    bool any = false;
    std::vector<uint32_t> pixels(size_t(width) * size_t(height), 0);
    for (unsigned r = 0; r < sub.num_rects; ++r) {
        const AVSubtitleRect *rect = sub.rects[r];
        if (rect->type != SUBTITLE_BITMAP || !rect->data[0] || !rect->data[1])
            continue;
        const auto *palette = reinterpret_cast<const uint32_t *>(rect->data[1]);
        for (int y = 0; y < rect->h; ++y) {
            const int cy = rect->y + y;
            if (cy < 0 || cy >= height)
                continue;
            for (int x = 0; x < rect->w; ++x) {
                const int cx = rect->x + x;
                if (cx < 0 || cx >= width)
                    continue;
                const uint32_t c = palette[rect->data[0][y * rect->linesize[0] + x]];
                const uint32_t a = c >> 24;
                if (!a)
                    continue;
                const uint32_t red = ((c >> 16) & 0xff) * a / 255;
                const uint32_t green = ((c >> 8) & 0xff) * a / 255;
                const uint32_t blue = (c & 0xff) * a / 255;
                pixels[size_t(cy) * size_t(width) + size_t(cx)] = a << 24 | red << 16 | green << 8 | blue;
                any = true;
            }
        }
    }
    if (any) {
        out.width = width;
        out.height = height;
        out.pixels = std::move(pixels);
    }
    return out;
}

int displayWidth(int width, AVRational sar)
{
    const double ratio = sar.num > 0 && sar.den > 0 ? double(sar.num) / sar.den : 1;
    return int(std::lround(width * ratio));
}

}

void setLogger(void (*fn)(const char *))
{
    logger = fn;
}

void log(const char *format, ...)
{
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    if (logger)
        logger(text);
    else
        fprintf(stderr, "player: %s\n", text);
}

Converter::~Converter()
{
    sws_freeContext(m_sws);
}

bool Converter::convert(const AVFrame *frame, AVPixelFormat format, uint8_t *bits, int stride)
{
    m_sws = sws_getCachedContext(m_sws, frame->width, frame->height, AVPixelFormat(frame->format), frame->width,
                                 frame->height, format, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!m_sws)
        return false;
    // BT.709 for HD, BT.601 for SD when the stream doesn't say.
    int space = frame->colorspace;
    if (space == AVCOL_SPC_UNSPECIFIED)
        space = frame->height > 576 ? AVCOL_SPC_BT709 : AVCOL_SPC_BT470BG;
    const int *coefficients = sws_getCoefficients(space);
    sws_setColorspaceDetails(m_sws, coefficients, frame->color_range == AVCOL_RANGE_JPEG, coefficients, 1, 0,
                             1 << 16, 1 << 16);
    uint8_t *planes[1] = {bits};
    int strides[1] = {stride};
    sws_scale(m_sws, frame->data, frame->linesize, 0, frame->height, planes, strides);
    return true;
}

// One stream from start to stop: read and decoded on one thread, shown on
// another.
class Session
{
public:
    Session(Host *host, std::shared_ptr<TsSource> source, Options options, bool paused, float volume,
            Deinterlace deinterlace, bool video);
    ~Session();

    void setPaused(bool paused);
    void selectAudio(int index) { m_wantAudio = index; }
    void selectSubtitles(int id) { m_wantSubtitles = id; }
    void setVolume(float volume)
    {
        m_volume = volume;
        std::lock_guard lock(m_mutex);
        m_sound->setVolume(volume);
    }
    void setDeinterlace(Deinterlace mode) { m_deinterlace = mode; }
    void renewSound() { m_renewSound = true; }
    void setVideo(bool on) { m_wantVideo = on ? 1 : 0; }

    TsSource &source() const { return *m_input; }
    // Done on the session's thread, before the next packet.
    void seekTo(int64_t offset)
    {
        m_seekOffset = offset;
        m_input->wake();
        m_changed.notify_all();
    }
    // The end of a file was reached.
    bool ended() const { return m_ended; }
    // From the stream: the first timestamp and the length, in seconds; NAN
    // when unknown.
    double startTime() const { return m_startTime; }
    double duration() const { return m_duration; }
    // What plays now: its timestamp, and the byte offset it came from.
    double playingTime() const
    {
        std::lock_guard lock(m_mutex);
        return clock();
    }
    int64_t playingOffset() const;

private:
    // Decoded pictures with their stream time, for the drawing thread: a
    // frame from FFmpeg, or a picture the system decoder holds.
    struct Picture
    {
        AVFrame *frame;
        double at;
        int64_t id = -1;
    };

    void run();
    bool nextPacket(AVPacket *packet);
    bool open();
    void skipUnknown();
    void findFieldOrder(int index);
    bool beforePicture(const AVPacket *packet);
    void close();
    AVCodecContext *openVideo(int index);
    bool openHardware(int index);
    void feedHardware(const AVPacket *packet);
    void pumpHardware();
    void hardwareFailed(const char *what);
    void closeHardware();
    AVCodecContext *openCodec(int index);
    int pickAudio() const;
    void switchAudio(int index);
    void switchVideo(bool on);
    void reportTracks();
    std::vector<SubtitleTrack> subtitleTracks() const;
    void switchSubtitles(int id);
    void subtitlePacket(const AVPacket *packet);
    // With m_mutex held: shows `sub` once the clock reaches `at`.
    void queueSubtitle(double at, Subtitle sub);
    void decodeVideo(const AVPacket *packet);
    void decodeAudio(const AVPacket *packet);
    void videoFrame(AVFrame *frame);
    bool setUpDeinterlacer(const AVFrame *frame, AVRational tb, bool all);
    void renewSoundNow();
    static AVPixelFormat pickFormat(AVCodecContext *ctx, const AVPixelFormat *formats);
    void queuePicture(const AVFrame *frame, AVRational tb);
    void queueHardware(int64_t id, double at);
    void playAudio(const AVFrame *frame);
    void queued(double at);
    void startClock();
    bool soundReady() const;
    void startOver();
    double clock() const;
    void show();
    // With m_mutex held: frees a picture without showing it.
    void drop(Picture &p);
    size_t heldByHardware() const;

    static int readPacket(void *opaque, uint8_t *data, int size);
    static int64_t seekPacket(void *opaque, int64_t offset, int whence);
    static int interrupted(void *opaque);
    void seekBytes(int64_t offset);
    void notePosition(const AVPacket *packet);

    Host *m_host;
    std::shared_ptr<TsSource> m_input;
    Options m_options;
    std::unique_ptr<Sound> m_sound;
    std::atomic<float> m_volume;
    std::atomic<Deinterlace> m_deinterlace;
    std::atomic<bool> m_renewSound{false};
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_paused;
    std::atomic<int> m_wantAudio{-1};
    std::atomic<int> m_wantVideo{-1};
    std::atomic<int> m_wantSubtitles{-2};
    std::atomic<int64_t> m_seekOffset{-1};
    std::atomic<bool> m_ended{false};
    std::atomic<double> m_startTime{NAN};
    std::atomic<double> m_duration{NAN};
    struct Position
    {
        double time;
        int64_t offset;
    };
    mutable std::mutex m_positionMutex;
    std::deque<Position> m_positions;

    AVFormatContext *m_format = nullptr;
    // Read ahead by open(), for run().
    std::deque<AVPacket *> m_ahead;
    // At the start and after a seek, the sound begins with the first keyframe.
    bool m_align = true;
    double m_keyAt = NAN;
    double m_soundFrom = NAN;
    AVCodecContext *m_videoCtx = nullptr;
    // For the drawing thread, which must not touch m_videoCtx.
    std::atomic<AVCodecID> m_videoCodec{AV_CODEC_ID_NONE};
    AVCodecContext *m_audioCtx = nullptr;
    int m_videoIndex = -1;
    int m_audioIndex = -1;
    // The video isn't decoded, as while the app is in the background; the
    // sound keeps the clock.
    bool m_videoOff = false;
    // FFmpeg's decoder waits for a keyframe after the video comes back.
    bool m_softWaitKey = false;
    // Subtitles: the track, its stream, and DVB's decoder or teletext's.
    int m_subtitleId = -1;
    int m_subtitleIndex = -1;
    int m_teletextPage = 0;
    bool m_teletextPossible = false;
    AVCodecContext *m_subtitleCtx = nullptr;
    std::unique_ptr<TeletextReader> m_teletext;
    std::vector<TextLine> m_teletextLines;
    // The system decoder; packets wait in m_pending until it takes them,
    // from a keyframe on.
    std::unique_ptr<HardwareVideo> m_hardware;
    std::atomic<bool> m_useHardware{false};
    std::deque<AVPacket *> m_pending;
    bool m_waitKey = true;
    bool m_fed = false;
    double m_lastOutput = 0;

    AVFilterGraph *m_graph = nullptr;
    AVFilterContext *m_source = nullptr;
    AVFilterContext *m_sink = nullptr;
    int m_graphWidth = 0;
    int m_graphHeight = 0;
    int m_graphFormat = -1;
    bool m_graphAll = false;
    // FFmpeg's hardware decoding: the device, and the format of its frames.
    AVBufferRef *m_device = nullptr;
    AVPixelFormat m_hardwareFormat = AV_PIX_FMT_NONE;
    AVFrame *m_downloaded = av_frame_alloc();
    AVFrame *m_filtered = av_frame_alloc();

    SwrContext *m_swr = nullptr;
    AVChannelLayout m_swrLayout{};
    int m_swrFormat = -1;
    int m_swrRate = 0;

    mutable std::mutex m_mutex;
    std::condition_variable m_changed;
    std::deque<Picture> m_pictures;
    struct Timed
    {
        double at;
        Subtitle sub;
    };
    std::deque<Timed> m_subtitles;
    bool m_subtitleShown = false;

    // The clock, in stream seconds. Without sound it runs on the system clock.
    std::atomic<bool> m_clockStarted{false};
    double m_start = NAN;
    double m_last = NAN;
    double m_firstAudio = NAN;
    double m_systemStart = 0;
    double m_pausedAt = NAN;
    // Paused sound gives no timestamps: the clock holds where it stopped.
    double m_heldAt = NAN;
    std::atomic<bool> m_reported{false};
    int m_videoWidth = 0;
    int m_videoHeight = 0;

    std::thread m_thread;
    std::thread m_shower;
};

Session::Session(Host *host, std::shared_ptr<TsSource> source, Options options, bool paused, float volume,
                 Deinterlace deinterlace, bool video)
    : m_host(host), m_input(std::move(source)), m_options(std::move(options)), m_sound(host->makeSound()),
      m_volume(volume), m_deinterlace(deinterlace), m_paused(paused), m_videoOff(!video)
{
    m_sound->setVolume(volume);
    m_thread = std::thread([this] { run(); });
    m_shower = std::thread([this] { show(); });
}

Session::~Session()
{
    m_stop = true;
    m_input->wake();
    m_changed.notify_all();
    m_thread.join();
    m_shower.join();
}

void Session::setPaused(bool paused)
{
    std::lock_guard lock(m_mutex);
    if (paused == m_paused)
        return;
    m_paused = paused;
    if (!m_clockStarted)
        return;
    if (paused)
        m_heldAt = clock();
    if (m_sound->isOpen()) {
        if (paused)
            m_sound->pause();
        else
            m_sound->start();
    }
    // The system clock stands still while paused, and goes on from where
    // the clock held.
    if (paused) {
        m_pausedAt = now();
    } else if (!std::isnan(m_heldAt)) {
        m_start = m_heldAt;
        m_systemStart = now();
        m_pausedAt = NAN;
        m_heldAt = NAN;
    } else if (!std::isnan(m_pausedAt)) {
        m_systemStart += now() - m_pausedAt;
        m_pausedAt = NAN;
    }
    m_changed.notify_all();
}

int Session::readPacket(void *opaque, uint8_t *data, int size)
{
    auto *s = static_cast<Session *>(opaque);
    s->skipUnknown();
    // A seek waits for no data: it is done before the next packet.
    while (!s->m_stop && s->m_seekOffset < 0) {
        // The decoder takes a few packets at a time, so it goes on while we wait.
        const bool feeding = s->m_useHardware && !s->m_pending.empty();
        if (feeding)
            s->pumpHardware();
        const int n = s->m_input->read(data, size, feeding ? 10 : 100);
        if (n > 0)
            return n;
        if (n < 0)
            break;
    }
    return AVERROR_EOF;
}

int64_t Session::seekPacket(void *opaque, int64_t offset, int whence)
{
    TsSource &source = *static_cast<Session *>(opaque)->m_input;
    const int64_t size = source.size();
    switch (whence & ~AVSEEK_FORCE) {
    case AVSEEK_SIZE:
        return size;
    case SEEK_SET:
        break;
    case SEEK_CUR:
        offset += source.position();
        break;
    case SEEK_END:
        if (size < 0)
            return -1;
        offset += size;
        break;
    default:
        return -1;
    }
    return source.seek(offset) ? source.position() : -1;
}

void Session::seekBytes(int64_t offset)
{
    // The I/O stopped at the request; it can go on now.
    if (avformat_seek_file(m_format, -1, INT64_MIN, offset, INT64_MAX, AVSEEK_FLAG_BYTE) < 0) {
        avio_seek(m_format->pb, offset, SEEK_SET);
        avformat_flush(m_format);
    }
    m_format->pb->eof_reached = 0;
    m_format->pb->error = 0;
    m_ended = false;
    if (m_videoCtx)
        avcodec_flush_buffers(m_videoCtx);
    if (m_audioCtx)
        avcodec_flush_buffers(m_audioCtx);
    if (m_subtitleCtx)
        avcodec_flush_buffers(m_subtitleCtx);
    m_teletextLines.clear();
    avfilter_graph_free(&m_graph);
    {
        std::lock_guard lock(m_mutex);
        startOver();
        if (m_hardware)
            m_hardware->flush();
    }
    for (AVPacket *packet : m_pending)
        av_packet_free(&packet);
    m_pending.clear();
    for (AVPacket *packet : m_ahead)
        av_packet_free(&packet);
    m_ahead.clear();
    m_align = true;
    m_keyAt = NAN;
    m_soundFrom = NAN;
    m_waitKey = true;
    m_fed = false;
    std::lock_guard lock(m_positionMutex);
    m_positions.clear();
}

void Session::notePosition(const AVPacket *packet)
{
    if (packet->pts == AV_NOPTS_VALUE || packet->pos < 0)
        return;
    const double time = seconds(packet->pts, m_format->streams[packet->stream_index]->time_base);
    std::lock_guard lock(m_positionMutex);
    if (!m_positions.empty() && time - m_positions.back().time < 0.2 && time >= m_positions.back().time)
        return;
    m_positions.push_back({time, packet->pos});
    while (m_positions.size() > 600)
        m_positions.pop_front();
}

int64_t Session::playingOffset() const
{
    const double t = playingTime();
    std::lock_guard lock(m_positionMutex);
    if (m_positions.empty())
        return -1;
    if (std::isnan(t))
        return m_positions.front().offset;
    int64_t offset = m_positions.front().offset;
    for (const Position &p : m_positions) {
        if (p.time > t)
            break;
        offset = p.offset;
    }
    return offset;
}

int Session::interrupted(void *opaque)
{
    return static_cast<Session *>(opaque)->m_stop ? 1 : 0;
}

bool Session::nextPacket(AVPacket *packet)
{
    if (m_ahead.empty())
        return av_read_frame(m_format, packet) >= 0;
    av_packet_move_ref(packet, m_ahead.front());
    av_packet_free(&m_ahead.front());
    m_ahead.pop_front();
    return true;
}

// Whether this sound comes before the first whole picture. Playing it would
// hold the picture back, for up to two seconds.
bool Session::beforePicture(const AVPacket *packet)
{
    if (!m_align || m_videoIndex < 0 || m_videoOff || packet->pts == AV_NOPTS_VALUE)
        return false;
    const double at = seconds(packet->pts, m_format->streams[packet->stream_index]->time_base);
    if (std::isnan(m_soundFrom))
        m_soundFrom = at;
    if ((std::isnan(m_keyAt) || at < m_keyAt) && std::fabs(at - m_soundFrom) < MaxJump)
        return true;
    m_align = false;
    return false;
}

void Session::run()
{
    if (!open() && !m_stop) {
        m_host->failed("The stream holds nothing that can be played.");
    } else if (!m_stop) {
        AVPacket *packet = av_packet_alloc();
        for (;;) {
            const int64_t seekTo = m_seekOffset.exchange(-1);
            if (seekTo >= 0)
                seekBytes(seekTo);
            if (m_stop)
                break;
            if (!nextPacket(packet)) {
                if (m_seekOffset >= 0)
                    continue;
                if (m_stop)
                    break;
                m_ended = true;
                m_host->ended();
                if (!m_input->canSeek())
                    break;
                // At the end of a file: it can still go back.
                while (!m_stop && m_seekOffset < 0)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
            if (m_renewSound.exchange(false))
                renewSoundNow();
            const int want = m_wantAudio.exchange(-1);
            if (want >= 0 && want != m_audioIndex)
                switchAudio(want);
            const int wantVideo = m_wantVideo.exchange(-1);
            if (wantVideo >= 0 && (wantVideo == 1) == m_videoOff)
                switchVideo(wantVideo == 1);
            const int wantSubtitles = m_wantSubtitles.exchange(-2);
            if (wantSubtitles != -2 && wantSubtitles != m_subtitleId)
                switchSubtitles(wantSubtitles);
            if (packet->stream_index == (m_videoIndex >= 0 ? m_videoIndex : m_audioIndex))
                notePosition(packet);
            if (packet->stream_index == m_videoIndex) {
                if (m_align && std::isnan(m_keyAt) && (packet->flags & AV_PKT_FLAG_KEY) && packet->pts != AV_NOPTS_VALUE)
                    m_keyAt = seconds(packet->pts, m_format->streams[m_videoIndex]->time_base);
                if (m_useHardware) {
                    feedHardware(packet);
                } else if (m_videoCtx && (!m_softWaitKey || (packet->flags & AV_PKT_FLAG_KEY))) {
                    m_softWaitKey = false;
                    decodeVideo(packet);
                }
            } else if (m_useHardware) {
                pumpHardware();
            }
            if (packet->stream_index == m_audioIndex) {
                if (!beforePicture(packet))
                    decodeAudio(packet);
            } else if (packet->stream_index == m_subtitleIndex) {
                subtitlePacket(packet);
            }
            av_packet_unref(packet);
        }
        av_packet_free(&packet);
    }
    close();
}

// Keeps FFmpeg from reading on until analyzeduration is over, once it knows
// the streams of this channel: for the PMTs of the transponder's other
// channels, which don't come, and for streams of a type it doesn't know.
void Session::skipUnknown()
{
    if (!m_format || m_format->nb_streams == 0)
        return;
    m_format->ctx_flags &= ~AVFMTCTX_NOHEADER;
    for (unsigned i = 0; i < m_format->nb_streams; ++i) {
        AVCodecParameters *par = m_format->streams[i]->codecpar;
        if (par->codec_type == AVMEDIA_TYPE_UNKNOWN && par->codec_id == AV_CODEC_ID_NONE)
            par->codec_type = AVMEDIA_TYPE_DATA;
    }
}

// FFmpeg often doesn't tell after such a short look: decodes one picture to see
// whether the video is interlaced. The packets are kept for run().
void Session::findFieldOrder(int index)
{
    AVCodecParameters *par = m_format->streams[index]->codecpar;
    const AVCodec *codec = avcodec_find_decoder(par->codec_id);
    if (par->field_order != AV_FIELD_UNKNOWN || par->width <= 0 || !codec)
        return;
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(ctx, par);
    ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
    ctx->thread_count = 1;
    AVFrame *frame = av_frame_alloc();
    bool key = false;
    if (avcodec_open2(ctx, codec, nullptr) >= 0) {
        for (int pictures = 0; pictures < 100 && !m_stop && m_seekOffset < 0;) {
            AVPacket *packet = av_packet_alloc();
            if (av_read_frame(m_format, packet) < 0) {
                av_packet_free(&packet);
                break;
            }
            m_ahead.push_back(packet);
            if (packet->stream_index != index)
                continue;
            ++pictures;
            key = key || (packet->flags & AV_PKT_FLAG_KEY);
            if (!key || avcodec_send_packet(ctx, packet) < 0 || avcodec_receive_frame(ctx, frame) < 0)
                continue;
            const int flags = frame->flags;
            par->field_order = !(flags & AV_FRAME_FLAG_INTERLACED) ? AV_FIELD_PROGRESSIVE
                : (flags & AV_FRAME_FLAG_TOP_FIELD_FIRST)          ? AV_FIELD_TT
                                                                   : AV_FIELD_BB;
            break;
        }
    }
    av_frame_free(&frame);
    avcodec_free_context(&ctx);
}

bool Session::open()
{
    constexpr int ioSize = 64 * 1024;
    auto *ioBuffer = static_cast<unsigned char *>(av_malloc(ioSize));
    AVIOContext *io = avio_alloc_context(ioBuffer, ioSize, 0, this, readPacket, nullptr,
                                         m_input->canSeek() ? seekPacket : nullptr);
    m_format = avformat_alloc_context();
    m_format->pb = io;
    m_format->flags |= AVFMT_FLAG_CUSTOM_IO;
    m_format->interrupt_callback = {interrupted, this};

    AVDictionary *options = nullptr;
    av_dict_set(&options, "analyzeduration", "1500000", 0);
    // The pictures come with their times, so the frame rate isn't needed.
    av_dict_set(&options, "fpsprobesize", "0", 0);
    // Don't wait long for streams FFmpeg can't identify.
    av_dict_set(&options, "max_probe_packets", "10", 0);
    // The timeshift ring has no end to find a length at.
    if (dynamic_cast<RingSource *>(m_input.get()))
        av_dict_set(&options, "skip_estimate_duration_from_pts", "1", 0);
    if (avformat_open_input(&m_format, nullptr, av_find_input_format("mpegts"), &options) < 0) {
        av_dict_free(&options);
        // avformat_open_input frees the context on failure, not the I/O.
        av_freep(&io->buffer);
        avio_context_free(&io);
        return false;
    }
    av_dict_free(&options);
    skipUnknown();
    if (avformat_find_stream_info(m_format, nullptr) < 0)
        return false;
    if (m_format->start_time != AV_NOPTS_VALUE)
        m_startTime = double(m_format->start_time) / AV_TIME_BASE;
    if (m_format->duration > 0)
        m_duration = double(m_format->duration) / AV_TIME_BASE;

    m_videoIndex = av_find_best_stream(m_format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    m_audioIndex = pickAudio();
    if (m_videoIndex >= 0)
        findFieldOrder(m_videoIndex);
    if (m_videoIndex >= 0 && !m_videoOff) {
        m_useHardware = openHardware(m_videoIndex);
        if (!m_useHardware)
            m_videoCtx = openVideo(m_videoIndex);
    }
    m_audioCtx = openCodec(m_audioIndex);
    if (!m_videoCtx && !m_useHardware && !m_videoOff)
        m_videoIndex = -1;
    // Without sound there is no clock to keep while the video is off.
    if (m_videoOff && !m_audioCtx)
        m_videoIndex = -1;
    if (!m_audioCtx)
        m_audioIndex = -1;
    log("playing stream %d (video) and %d (sound)", m_videoIndex, m_audioIndex);
    reportTracks();
    m_teletextPossible = m_host->makeTeletext() != nullptr;
    int subtitles = -1;
    if (!m_options.subtitleLanguage.empty()) {
        for (const SubtitleTrack &t : subtitleTracks()) {
            if (t.language == m_options.subtitleLanguage) {
                subtitles = t.id;
                break;
            }
        }
    }
    switchSubtitles(subtitles);
    return m_videoCtx || m_useHardware || m_audioCtx;
}

// Off: the decoder and its pictures go, and the sound keeps the clock. On:
// a new decoder, from the next keyframe.
void Session::switchVideo(bool on)
{
    if (m_videoIndex < 0)
        return;
    if (!on) {
        closeHardware();
        avcodec_free_context(&m_videoCtx);
        avfilter_graph_free(&m_graph);
        std::lock_guard lock(m_mutex);
        for (Picture &p : m_pictures)
            drop(p);
        m_pictures.clear();
        m_videoOff = true;
        m_changed.notify_all();
        log("video off");
        return;
    }
    m_videoOff = false;
    m_useHardware = openHardware(m_videoIndex);
    if (!m_useHardware) {
        m_videoCtx = openVideo(m_videoIndex);
        m_softWaitKey = true;
    }
    log("video on");
}

void Session::close()
{
    closeHardware();
    avcodec_free_context(&m_subtitleCtx);
    avcodec_free_context(&m_videoCtx);
    avcodec_free_context(&m_audioCtx);
    avfilter_graph_free(&m_graph);
    av_frame_free(&m_filtered);
    av_frame_free(&m_downloaded);
    av_buffer_unref(&m_device);
    swr_free(&m_swr);
    av_channel_layout_uninit(&m_swrLayout);
    m_sound->close();
    for (AVPacket *packet : m_ahead)
        av_packet_free(&packet);
    m_ahead.clear();
    if (m_format) {
        AVIOContext *io = m_format->pb;
        avformat_close_input(&m_format);
        if (io) {
            av_freep(&io->buffer);
            avio_context_free(&io);
        }
    }
    std::lock_guard lock(m_mutex);
    for (Picture &p : m_pictures)
        drop(p);
    m_pictures.clear();
}

// FFmpeg's own decoder.
AVCodecContext *Session::openVideo(int index)
{
    const AVStream *st = m_format->streams[index];
    const AVCodec *codec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!codec)
        return nullptr;
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(ctx, st->codecpar);
    ctx->pkt_timebase = st->time_base;
    m_videoCodec = codec->id;
    m_hardwareFormat = AV_PIX_FMT_NONE;
    AVHWDeviceType type = m_options.hardware;
    // VideoToolbox takes interlaced H.264 but returns broken, green
    // pictures for its fields; SD decodes fast enough without it.
    const AVFieldOrder order = st->codecpar->field_order;
    if (type == AV_HWDEVICE_TYPE_VIDEOTOOLBOX && order != AV_FIELD_PROGRESSIVE && order != AV_FIELD_UNKNOWN)
        type = AV_HWDEVICE_TYPE_NONE;
    for (int i = 0; type != AV_HWDEVICE_TYPE_NONE; ++i) {
        const AVCodecHWConfig *config = avcodec_get_hw_config(codec, i);
        if (!config)
            break;
        if ((config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) && config->device_type == type) {
            m_hardwareFormat = config->pix_fmt;
            break;
        }
    }
    if (m_hardwareFormat != AV_PIX_FMT_NONE && !m_device
        && av_hwdevice_ctx_create(&m_device, type, nullptr, nullptr, 0) < 0)
        m_hardwareFormat = AV_PIX_FMT_NONE;
    if (m_hardwareFormat != AV_PIX_FMT_NONE) {
        ctx->hw_device_ctx = av_buffer_ref(m_device);
        ctx->opaque = this;
        ctx->get_format = pickFormat;
    } else {
        ctx->thread_count = 0;
        ctx->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
    }
    const int ret = avcodec_open2(ctx, codec, nullptr);
    char error[AV_ERROR_MAX_STRING_SIZE] = "open";
    if (ret < 0)
        av_strerror(ret, error, sizeof error);
    log("video decoder %s%s%s, %dx%d: %s", codec->name, m_hardwareFormat != AV_PIX_FMT_NONE ? " with " : "",
        m_hardwareFormat != AV_PIX_FMT_NONE ? av_hwdevice_get_type_name(type) : "", st->codecpar->width,
        st->codecpar->height, error);
    if (ret < 0)
        avcodec_free_context(&ctx);
    return ctx;
}

// The hardware format where the decoder offers it; else FFmpeg falls back
// to its software decoding.
AVPixelFormat Session::pickFormat(AVCodecContext *ctx, const AVPixelFormat *formats)
{
    const auto *self = static_cast<const Session *>(ctx->opaque);
    for (const AVPixelFormat *f = formats; *f != AV_PIX_FMT_NONE; ++f) {
        if (*f == self->m_hardwareFormat)
            return *f;
    }
    log("no hardware decoding for this stream");
    for (const AVPixelFormat *f = formats; *f != AV_PIX_FMT_NONE; ++f) {
        const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(*f);
        if (desc && !(desc->flags & AV_PIX_FMT_FLAG_HWACCEL))
            return *f;
    }
    return formats[0];
}

// The system decoder, for progressive video: decoders in phones often
// refuse interlaced video.
bool Session::openHardware(int index)
{
    const AVStream *st = m_format->streams[index];
    const AVFieldOrder order = st->codecpar->field_order;
    if (order != AV_FIELD_PROGRESSIVE && order != AV_FIELD_UNKNOWN) {
        log("interlaced video: decoded by FFmpeg");
        return false;
    }
    // Without a size the stream wasn't read far enough to tell.
    if (st->codecpar->width <= 0 || st->codecpar->height <= 0)
        return false;
    std::unique_ptr<HardwareVideo> hardware = m_host->makeHardwareVideo(st);
    if (!hardware)
        return false;
    std::lock_guard lock(m_mutex);
    m_hardware = std::move(hardware);
    m_waitKey = true;
    m_fed = false;
    return true;
}

void Session::feedHardware(const AVPacket *packet)
{
    if (m_waitKey) {
        if (!(packet->flags & AV_PKT_FLAG_KEY))
            return;
        m_waitKey = false;
    }
    if (AVPacket *copy = av_packet_clone(packet))
        m_pending.push_back(copy);
    pumpHardware();
    // The decoder waits for its pictures to be shown; so do we, but not for
    // long.
    const AVRational tb = m_format->streams[m_videoIndex]->time_base;
    auto span = [&] {
        return m_pending.size() < 2 ? 0.0 : seconds(m_pending.back()->dts - m_pending.front()->dts, tb);
    };
    if (!m_clockStarted && span() > LongPreroll) {
        std::lock_guard lock(m_mutex);
        if (!m_pictures.empty())
            startClock();
    }
    while (!m_stop && m_seekOffset < 0 && m_useHardware && span() > MaxPending) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        pumpHardware();
    }
}

// Gives the decoder the packets it has room for, and queues what it has done.
void Session::pumpHardware()
{
    const AVRational tb = m_format->streams[m_videoIndex]->time_base;
    while (!m_pending.empty()) {
        AVPacket *packet = m_pending.front();
        const int64_t ts = packet->pts != AV_NOPTS_VALUE ? packet->pts : packet->dts;
        const int64_t us = ts == AV_NOPTS_VALUE ? 0 : av_rescale_q(ts, tb, AVRational{1, 1000000});
        const HardwareVideo::Result sent = m_hardware->send(packet, us);
        if (sent == HardwareVideo::Again)
            break;
        if (sent == HardwareVideo::Failed)
            return hardwareFailed("refused data");
        m_pending.pop_front();
        av_packet_free(&packet);
        if (!m_fed) {
            m_fed = true;
            m_lastOutput = now();
        }
    }
    for (;;) {
        int64_t id = -1;
        int64_t us = 0;
        const HardwareVideo::Result got = m_hardware->receive(id, us);
        if (got == HardwareVideo::Again)
            break;
        if (got == HardwareVideo::Failed)
            return hardwareFailed("failed");
        m_lastOutput = now();
        queueHardware(id, double(us) / 1e6);
        if (!m_useHardware)
            return;
    }
    // Taking data and giving nothing back, though no picture of its waits to
    // be shown: it has given up without saying so.
    if (!m_fed || m_paused || now() - m_lastOutput <= Stalled)
        return;
    {
        std::lock_guard lock(m_mutex);
        if (heldByHardware() > 0)
            return;
    }
    hardwareFailed("stalled");
}

// FFmpeg's decoder takes over for the rest of the session, with the packets
// the system decoder hadn't taken yet.
void Session::hardwareFailed(const char *what)
{
    log("system decoder %s: FFmpeg takes over", what);
    std::deque<AVPacket *> pending;
    pending.swap(m_pending);
    closeHardware();
    m_videoCtx = openVideo(m_videoIndex);
    for (AVPacket *packet : pending) {
        if (m_videoCtx)
            decodeVideo(packet);
        av_packet_free(&packet);
    }
}

void Session::closeHardware()
{
    m_useHardware = false;
    {
        std::lock_guard lock(m_mutex);
        // Its pictures go with it.
        for (auto it = m_pictures.begin(); it != m_pictures.end();) {
            if (it->id >= 0) {
                drop(*it);
                it = m_pictures.erase(it);
            } else {
                ++it;
            }
        }
        m_hardware.reset();
    }
    for (AVPacket *packet : m_pending)
        av_packet_free(&packet);
    m_pending.clear();
}

void Session::drop(Picture &p)
{
    if (p.frame)
        av_frame_free(&p.frame);
    else if (p.id >= 0 && m_hardware)
        m_hardware->release(p.id, false);
    p.id = -1;
}

size_t Session::heldByHardware() const
{
    size_t n = 0;
    for (const Picture &p : m_pictures)
        n += p.id >= 0;
    return n;
}

AVCodecContext *Session::openCodec(int index)
{
    if (index < 0)
        return nullptr;
    const AVStream *st = m_format->streams[index];
    const AVCodec *codec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!codec)
        return nullptr;
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(ctx, st->codecpar);
    ctx->pkt_timebase = st->time_base;
    if (avcodec_open2(ctx, codec, nullptr) < 0)
        avcodec_free_context(&ctx);
    return ctx;
}

// The first track in a wanted language, audio description last.
int Session::pickAudio() const
{
    int best = av_find_best_stream(m_format, AVMEDIA_TYPE_AUDIO, -1, m_videoIndex, nullptr, 0);
    // FFmpeg prefers the stream it saw more of, which is chance after a short
    // look: of a channel's own sounds, take the one with the highest bitrate.
    if (const AVProgram *program = best < 0 ? nullptr : av_find_program_from_stream(m_format, nullptr, best)) {
        for (unsigned i = 0; i < program->nb_stream_indexes; ++i) {
            const int index = int(program->stream_index[i]);
            const AVStream *st = m_format->streams[index];
            const AVStream *old = m_format->streams[best];
            if (st->codecpar->codec_type != AVMEDIA_TYPE_AUDIO || !avcodec_find_decoder(st->codecpar->codec_id)
                || st->codecpar->sample_rate <= 0)
                continue;
            if (describes(st) != describes(old) ? describes(old)
                                                : st->codecpar->bit_rate > old->codecpar->bit_rate
                        || (st->codecpar->bit_rate == old->codecpar->bit_rate && index < best))
                best = index;
        }
    }
    for (const std::string &wanted : m_options.languages) {
        int found = -1;
        for (unsigned i = 0; i < m_format->nb_streams; ++i) {
            const AVStream *st = m_format->streams[i];
            if (st->codecpar->codec_type != AVMEDIA_TYPE_AUDIO || !avcodec_find_decoder(st->codecpar->codec_id))
                continue;
            if (languageOf(st) != wanted)
                continue;
            if (!describes(st))
                return int(i);
            if (found < 0)
                found = int(i);
        }
        if (found >= 0)
            return found;
    }
    return best;
}

void Session::switchAudio(int index)
{
    if (index < 0 || unsigned(index) >= m_format->nb_streams
        || m_format->streams[index]->codecpar->codec_type != AVMEDIA_TYPE_AUDIO)
        return;
    AVCodecContext *ctx = openCodec(index);
    if (!ctx)
        return;
    avcodec_free_context(&m_audioCtx);
    m_audioCtx = ctx;
    m_audioIndex = index;
    m_sound->flush();
    reportTracks();
}

void Session::reportTracks()
{
    std::vector<AudioTrack> tracks;
    for (unsigned i = 0; i < m_format->nb_streams; ++i) {
        const AVStream *st = m_format->streams[i];
        if (st->codecpar->codec_type != AVMEDIA_TYPE_AUDIO || !avcodec_find_decoder(st->codecpar->codec_id))
            continue;
        std::string detail = describes(st) ? "Audio description" : "";
        const std::string codec = soundName(st);
        if (!codec.empty())
            detail += (detail.empty() ? "" : " \u00b7 ") + codec;
        tracks.push_back({int(i), languageOf(st), detail});
    }
    m_host->tracks(tracks, m_audioIndex);
}

std::vector<SubtitleTrack> Session::subtitleTracks() const
{
    // DVB uses either of the two codes ISO 639-2 has for some languages.
    auto normal = [](std::string code) {
        static const char *const pairs[][2] = {{"ger", "deu"}, {"fre", "fra"}, {"dut", "nld"}, {"cze", "ces"},
                                               {"gre", "ell"}, {"chi", "zho"}, {"per", "fas"}, {"rum", "ron"},
                                               {"slo", "slk"}, {"alb", "sqi"}, {"ice", "isl"}, {"mac", "mkd"}};
        for (char &c : code)
            c = char(av_tolower(c));
        for (const auto &pair : pairs) {
            if (code == pair[0])
                return std::string(pair[1]);
        }
        return code;
    };
    std::vector<SubtitleTrack> tracks;
    for (unsigned i = 0; i < m_format->nb_streams; ++i) {
        const AVStream *st = m_format->streams[i];
        const AVCodecParameters *par = st->codecpar;
        if (par->codec_id == AV_CODEC_ID_DVB_SUBTITLE) {
            tracks.push_back({trackId(int(i), 0), normal(firstLanguage(st)),
                              (st->disposition & AV_DISPOSITION_HEARING_IMPAIRED) != 0, 0});
        } else if (par->codec_id == AV_CODEC_ID_DVB_TELETEXT && m_teletextPossible) {
            // Two bytes a page, as in the teletext descriptor: type and
            // magazine, then the page. Types 2 and 5 are subtitles.
            for (int k = 0; k + 1 < par->extradata_size; k += 2) {
                const int type = par->extradata[k] >> 3;
                if (type != 2 && type != 5)
                    continue;
                const int magazine = par->extradata[k] & 7;
                const int page = (magazine ? magazine : 8) << 8 | par->extradata[k + 1];
                tracks.push_back({trackId(int(i), page), normal(firstLanguage(st, size_t(k / 2))), type == 5, page});
            }
        }
    }
    return tracks;
}

void Session::switchSubtitles(int id)
{
    avcodec_free_context(&m_subtitleCtx);
    m_teletext.reset();
    m_teletextLines.clear();
    m_subtitleId = -1;
    m_subtitleIndex = -1;
    {
        std::lock_guard lock(m_mutex);
        m_subtitles.clear();
        queueSubtitle(-1, {});
    }
    const int index = id >> 16;
    if (id >= 0 && unsigned(index) < m_format->nb_streams) {
        const AVCodecParameters *par = m_format->streams[index]->codecpar;
        if (par->codec_id == AV_CODEC_ID_DVB_SUBTITLE) {
            m_subtitleCtx = openCodec(index);
            if (m_subtitleCtx) {
                m_subtitleId = id;
                m_subtitleIndex = index;
            }
        } else if (par->codec_id == AV_CODEC_ID_DVB_TELETEXT) {
            m_teletext = m_host->makeTeletext();
            if (m_teletext) {
                m_teletextPage = id & 0xffff;
                m_subtitleId = id;
                m_subtitleIndex = index;
            }
        }
    }
    m_host->subtitleTracks(subtitleTracks(), m_subtitleId);
}

void Session::subtitlePacket(const AVPacket *packet)
{
    const AVRational tb = m_format->streams[m_subtitleIndex]->time_base;
    double at = packet->pts != AV_NOPTS_VALUE ? seconds(packet->pts, tb) : NAN;
    if (m_teletext) {
        m_teletext->feed(packet->data, packet->size);
        std::vector<TextLine> lines = m_teletext->lines(m_teletextPage);
        const bool same = lines.size() == m_teletextLines.size()
            && std::equal(lines.begin(), lines.end(), m_teletextLines.begin(),
                          [](const TextLine &a, const TextLine &b) { return a.text == b.text && a.colour == b.colour; });
        if (same)
            return;
        m_teletextLines = lines;
        Subtitle sub;
        sub.lines = std::move(lines);
        std::lock_guard lock(m_mutex);
        queueSubtitle(std::isnan(at) ? m_last : at, std::move(sub));
        return;
    }
    if (!m_subtitleCtx)
        return;
    AVSubtitle sub = {};
    int got = 0;
    if (avcodec_decode_subtitle2(m_subtitleCtx, &sub, &got, const_cast<AVPacket *>(packet)) < 0 || !got)
        return;
    if (std::isnan(at))
        at = m_last;
    const int width = m_subtitleCtx->width > 0 ? m_subtitleCtx->width : 720;
    const int height = m_subtitleCtx->height > 0 ? m_subtitleCtx->height : 576;
    Subtitle bitmap = dvbBitmap(sub, width, height);
    const bool shown = !bitmap.pixels.empty();
    std::lock_guard lock(m_mutex);
    queueSubtitle(at + sub.start_display_time / 1000.0, std::move(bitmap));
    if (shown && sub.end_display_time > sub.start_display_time && sub.end_display_time != UINT32_MAX)
        queueSubtitle(at + sub.end_display_time / 1000.0, {});
    avsubtitle_free(&sub);
}

void Session::queueSubtitle(double at, Subtitle sub)
{
    // A new subtitle replaces what was due after it, such as the clear at
    // the end of a DVB page's timeout, which would hold up the queue.
    while (!m_subtitles.empty() && m_subtitles.back().at > at)
        m_subtitles.pop_back();
    m_subtitles.push_back({at, std::move(sub)});
    // Subtitles come well ahead of their time, but not this far.
    while (m_subtitles.size() > 64)
        m_subtitles.pop_front();
    m_changed.notify_all();
}

void Session::decodeVideo(const AVPacket *packet)
{
    if (avcodec_send_packet(m_videoCtx, packet) < 0)
        return;
    AVFrame *frame = av_frame_alloc();
    while (!m_stop && avcodec_receive_frame(m_videoCtx, frame) >= 0) {
        videoFrame(frame);
        av_frame_unref(frame);
    }
    av_frame_free(&frame);
}

void Session::decodeAudio(const AVPacket *packet)
{
    if (avcodec_send_packet(m_audioCtx, packet) < 0)
        return;
    AVFrame *frame = av_frame_alloc();
    while (!m_stop && avcodec_receive_frame(m_audioCtx, frame) >= 0) {
        playAudio(frame);
        av_frame_unref(frame);
    }
    av_frame_free(&frame);
}

void Session::videoFrame(AVFrame *frame)
{
    frame->pts = frame->best_effort_timestamp;
    if (frame->pts == AV_NOPTS_VALUE)
        return;
    const AVRational tb = m_format->streams[m_videoIndex]->time_base;
    const Deinterlace mode = m_deinterlace;
    const bool interlaced = mode == Deinterlace::Always
        || (mode == Deinterlace::Auto && (frame->flags & AV_FRAME_FLAG_INTERLACED));
    if (frame->format == m_hardwareFormat && m_hardwareFormat != AV_PIX_FMT_NONE) {
        // As decoded, for a host that draws such frames itself.
        if (!interlaced && m_host->drawsHardwareFrames()) {
            queuePicture(frame, tb);
            return;
        }
        // Into memory, for the deinterlacer and for drawing.
        av_frame_unref(m_downloaded);
        if (av_hwframe_transfer_data(m_downloaded, frame, 0) < 0 || av_frame_copy_props(m_downloaded, frame) < 0)
            return;
        frame = m_downloaded;
    }
    if (!interlaced || !setUpDeinterlacer(frame, tb, mode == Deinterlace::Always)) {
        queuePicture(frame, tb);
        return;
    }
    // Interlaced (most SD, and 1080i): bwdif, one picture per field.
    if (av_buffersrc_add_frame_flags(m_source, frame, AV_BUFFERSRC_FLAG_KEEP_REF) >= 0) {
        const AVRational outTb = av_buffersink_get_time_base(m_sink);
        while (!m_stop && av_buffersink_get_frame(m_sink, m_filtered) >= 0) {
            if (m_filtered->pts != AV_NOPTS_VALUE)
                queuePicture(m_filtered, outTb);
            av_frame_unref(m_filtered);
        }
    }
}

bool Session::setUpDeinterlacer(const AVFrame *frame, AVRational tb, bool all)
{
    if (m_graph && m_graphWidth == frame->width && m_graphHeight == frame->height && m_graphFormat == frame->format
        && m_graphAll == all)
        return true;
    avfilter_graph_free(&m_graph);
    m_graph = avfilter_graph_alloc();
    char args[256];
    snprintf(args, sizeof args, "video_size=%dx%d:pix_fmt=%d:time_base=%d/%d:pixel_aspect=%d/%d", frame->width,
             frame->height, frame->format, tb.num, tb.den, std::max(frame->sample_aspect_ratio.num, 1),
             std::max(frame->sample_aspect_ratio.den, 1));
    AVFilterContext *bwdif = nullptr;
    const bool ok = avfilter_graph_create_filter(&m_source, avfilter_get_by_name("buffer"), "in", args, nullptr, m_graph) >= 0
        && avfilter_graph_create_filter(&bwdif, avfilter_get_by_name("bwdif"), "bwdif",
                                        all ? "mode=send_field:deint=all" : "mode=send_field:deint=interlaced",
                                        nullptr, m_graph) >= 0
        && avfilter_graph_create_filter(&m_sink, avfilter_get_by_name("buffersink"), "out", nullptr, nullptr, m_graph) >= 0
        && avfilter_link(m_source, 0, bwdif, 0) >= 0 && avfilter_link(bwdif, 0, m_sink, 0) >= 0
        && avfilter_graph_config(m_graph, nullptr) >= 0;
    if (!ok) {
        avfilter_graph_free(&m_graph);
        return false;
    }
    m_graphWidth = frame->width;
    m_graphHeight = frame->height;
    m_graphFormat = frame->format;
    m_graphAll = all;
    return true;
}

// A new output: the clock starts over with it.
void Session::renewSoundNow()
{
    std::lock_guard lock(m_mutex);
    startOver();
    m_sound->close();
    m_sound = m_host->makeSound();
    m_sound->setVolume(m_volume);
    // Opens it with the next sound.
    m_swrRate = 0;
}

// Waits while enough pictures are queued, then hands this one to the
// drawing thread.
void Session::queuePicture(const AVFrame *frame, AVRational tb)
{
    const double at = seconds(frame->pts, tb);
    std::unique_lock lock(m_mutex);
    auto full = [this] {
        const size_t n = m_pictures.size();
        if (n < MaxPictures)
            return false;
        return m_audioIndex < 0 || m_sound->queued() > LowSound
            || m_pictures.back().at - m_pictures.front().at >= MaxPictureSpan;
    };
    while (!m_stop && m_seekOffset < 0 && full()) {
        // A stopped clock lets only so much in: that is the preroll then.
        if (!m_clockStarted) {
            if (std::isnan(m_start))
                m_start = m_pictures.front().at;
            startClock();
        }
        m_changed.wait_for(lock, std::chrono::milliseconds(20));
    }
    if (m_stop || m_seekOffset >= 0)
        return;
    queued(at);
    AVFrame *copy = av_frame_clone(frame);
    if (!copy)
        return;
    m_pictures.push_back({copy, at});
    m_changed.notify_all();
}

// A picture of the system decoder: like queuePicture, but it never waits,
// as the decoder stops giving pictures by itself while too many wait to be
// shown.
void Session::queueHardware(int64_t id, double at)
{
    std::lock_guard lock(m_mutex);
    if (m_stop || m_seekOffset >= 0) {
        m_hardware->release(id, false);
        return;
    }
    queued(at);
    m_pictures.push_back({nullptr, at, id});
    if (!m_clockStarted && heldByHardware() >= HardwarePreroll && soundReady())
        startClock();
    m_changed.notify_all();
}

void Session::playAudio(const AVFrame *frame)
{
    const int64_t ts = frame->best_effort_timestamp;
    if (ts == AV_NOPTS_VALUE || frame->nb_samples <= 0)
        return;
    if (!m_swr || m_swrFormat != frame->format || m_swrRate != frame->sample_rate
        || av_channel_layout_compare(&m_swrLayout, &frame->ch_layout) != 0) {
        swr_free(&m_swr);
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        if (swr_alloc_set_opts2(&m_swr, &stereo, AV_SAMPLE_FMT_FLT, frame->sample_rate, &frame->ch_layout,
                                AVSampleFormat(frame->format), frame->sample_rate, 0, nullptr) < 0
            || swr_init(m_swr) < 0) {
            swr_free(&m_swr);
            return;
        }
        av_channel_layout_uninit(&m_swrLayout);
        av_channel_layout_copy(&m_swrLayout, &frame->ch_layout);
        m_swrFormat = frame->format;
        if (m_swrRate != frame->sample_rate || !m_sound->isOpen()) {
            m_swrRate = frame->sample_rate;
            // A new sound output: the clock starts over with it.
            std::lock_guard lock(m_mutex);
            const bool started = m_clockStarted;
            if (!m_sound->open(m_swrRate))
                return;
            if (started && !m_paused)
                m_sound->start();
        }
    }
    if (!m_sound->isOpen())
        return;
    const int capacity = swr_get_out_samples(m_swr, frame->nb_samples);
    std::vector<float> samples(size_t(capacity) * 2);
    uint8_t *out[1] = {reinterpret_cast<uint8_t *>(samples.data())};
    const int n = swr_convert(m_swr, out, capacity, frame->extended_data, frame->nb_samples);
    if (n <= 0)
        return;
    samples.resize(size_t(n) * 2);
    const double at = seconds(ts, m_format->streams[m_audioIndex]->time_base);

    std::unique_lock lock(m_mutex);
    while (!m_stop && m_seekOffset < 0 && m_sound->queued() > MaxSound) {
        // Nothing plays the queue any more: run() opens a new output.
        if (!m_paused && (m_renewSound || m_sound->lost())) {
            m_renewSound = true;
            return;
        }
        if (!m_clockStarted) {
            if (std::isnan(m_start))
                m_start = m_firstAudio;
            if (!std::isnan(m_start))
                startClock();
        }
        m_changed.wait_for(lock, std::chrono::milliseconds(20));
    }
    if (m_stop || m_seekOffset >= 0)
        return;
    // With a picture, the video sets the clock.
    if (m_videoIndex < 0 || m_videoOff)
        queued(at);
    else if (std::isnan(m_firstAudio))
        m_firstAudio = at;
    m_sound->write(std::move(samples), at);
    // The pictures were there first.
    if (!m_clockStarted && !m_pictures.empty() && soundReady()
        && (m_pictures.back().at - m_start >= Preroll || heldByHardware() >= HardwarePreroll))
        startClock();
    if (m_videoIndex < 0 && m_clockStarted && !m_reported) {
        m_reported = true;
        lock.unlock();
        m_host->started("radio");
    }
}

// Called with m_mutex held, with the time of each queued frame: starts the
// clock once enough is queued, and starts over on a jump in the timestamps.
void Session::queued(double at)
{
    if (!std::isnan(m_last) && std::fabs(at - m_last) > MaxJump)
        startOver();
    m_last = at;
    if (std::isnan(m_start))
        m_start = at;
    if (!m_clockStarted && at - m_start >= (soundReady() ? Preroll : LongPreroll))
        startClock();
}

// Whether enough sound is there to start with.
bool Session::soundReady() const
{
    return m_audioIndex < 0 || m_sound->queued() >= LowSound;
}

void Session::startClock()
{
    m_clockStarted = true;
    m_systemStart = now();
    m_pausedAt = m_paused ? m_systemStart : NAN;
    if (!m_paused)
        m_sound->start();
    m_changed.notify_all();
}

void Session::startOver()
{
    m_sound->pause();
    m_sound->flush();
    for (Picture &p : m_pictures)
        drop(p);
    m_pictures.clear();
    m_subtitles.clear();
    if (m_subtitleShown)
        m_subtitles.push_back({-1, {}});
    m_clockStarted = false;
    m_start = NAN;
    m_heldAt = NAN;
    m_last = NAN;
    m_firstAudio = NAN;
}

// Called with m_mutex held. The sound's time while it plays, else the system's.
double Session::clock() const
{
    if (!m_clockStarted)
        return NAN;
    if (!std::isnan(m_heldAt))
        return m_heldAt;
    const double heard = m_sound->clock();
    if (!std::isnan(heard))
        return heard;
    const double t = std::isnan(m_pausedAt) ? now() : m_pausedAt;
    return m_start + (t - m_systemStart);
}

// The drawing thread: shows each picture at its time.
void Session::show()
{
    std::unique_lock lock(m_mutex);
    while (!m_stop) {
        // Subtitles whose time has come; a clear (at -1) at once.
        const double now = m_clockStarted ? clock() : NAN;
        if (!m_subtitles.empty() && (m_subtitles.front().at < 0 || (!std::isnan(now) && m_subtitles.front().at <= now))) {
            Subtitle sub = std::move(m_subtitles.front().sub);
            m_subtitles.pop_front();
            m_subtitleShown = !sub.pixels.empty() || !sub.lines.empty();
            lock.unlock();
            m_host->subtitle(sub);
            lock.lock();
            continue;
        }
        // The first picture is shown at once, the others wait for the clock.
        if (m_pictures.empty() || (!m_clockStarted && m_reported)) {
            m_changed.wait_for(lock, std::chrono::milliseconds(50));
            continue;
        }
        Picture p = m_pictures.front();
        const double t = clock();
        if (!std::isnan(t) && p.at > t && m_reported) {
            const double wait = std::min(p.at - t, 0.05);
            m_changed.wait_for(lock, std::chrono::microseconds(int64_t(wait * 1e6)));
            continue;
        }
        m_pictures.pop_front();
        m_changed.notify_all();
        // Late ones are dropped, but never the first.
        if (!std::isnan(t) && t - p.at > Late && m_reported) {
            drop(p);
            continue;
        }
        if (p.id >= 0) {
            // Released under the lock, as the decoder may go.
            m_hardware->release(p.id, true);
            if (!m_reported) {
                m_reported = true;
                const AVStream *st = m_format->streams[m_videoIndex];
                const AVRational sar = st->sample_aspect_ratio.num ? st->sample_aspect_ratio : st->codecpar->sample_aspect_ratio;
                const int width = st->codecpar->width;
                const int height = st->codecpar->height;
                const AVCodecID codec = st->codecpar->codec_id;
                lock.unlock();
                m_host->videoSize(displayWidth(width, sar), height);
                m_host->started(videoInfo(width, height, codec, AVCOL_TRC_UNSPECIFIED));
                lock.lock();
            }
            continue;
        }
        lock.unlock();
        const int width = displayWidth(p.frame->width, p.frame->sample_aspect_ratio);
        if (width != m_videoWidth || p.frame->height != m_videoHeight) {
            m_videoWidth = width;
            m_videoHeight = p.frame->height;
            m_host->videoSize(width, p.frame->height);
        }
        m_host->draw(p.frame);
        if (!m_reported) {
            m_reported = true;
            m_host->started(videoInfo(p.frame->width, p.frame->height, m_videoCodec, p.frame->color_trc));
        }
        av_frame_free(&p.frame);
        lock.lock();
    }
}

Player::Player(Host *host) : m_host(host)
{
}

Player::~Player()
{
    stop();
}

void Player::play(std::shared_ptr<TsSource> source, Options options)
{
    stop();
    m_session = std::make_unique<Session>(m_host, std::move(source), std::move(options), m_paused, m_volume,
                                          m_deinterlace, m_video);
}

void Player::stop()
{
    m_session.reset();
}

void Player::setPaused(bool paused)
{
    m_paused = paused;
    if (m_session)
        m_session->setPaused(paused);
}

void Player::selectSubtitles(int id)
{
    if (m_session)
        m_session->selectSubtitles(id);
}

void Player::selectAudio(int id)
{
    if (m_session)
        m_session->selectAudio(id);
}

void Player::setDeinterlace(Deinterlace mode)
{
    m_deinterlace = mode;
    if (m_session)
        m_session->setDeinterlace(mode);
}

void Player::setVideo(bool on)
{
    m_video = on;
    if (m_session)
        m_session->setVideo(on);
}

void Player::renewSound()
{
    if (m_session)
        m_session->renewSound();
}

void Player::setVolume(float volume)
{
    m_volume = volume;
    if (m_session)
        m_session->setVolume(volume);
}

std::array<double, 4> Player::progress() const
{
    const Session *s = m_session.get();
    if (!s)
        return {0, 0, 0, 0};
    double position = 0;
    double duration = 0;
    bool live = false;
    const bool ended = s->ended();
    if (auto *ring = dynamic_cast<RingSource *>(&s->source())) {
        const double oldest = ring->oldestTime();
        const double newest = ring->newestTime();
        const int64_t offset = s->playingOffset();
        const double at = offset >= 0 ? ring->timeOf(offset) : newest;
        duration = std::max(0.0, newest - oldest);
        position = std::clamp(at - oldest, 0.0, duration);
        live = newest - at < 4;
    } else if (s->source().canSeek()) {
        const double start = s->startTime();
        const double clock = s->playingTime();
        position = !std::isnan(clock) && !std::isnan(start) ? std::max(0.0, clock - start) : 0;
        duration = std::isnan(s->duration()) ? 0 : s->duration();
        // A recording that runs grows past the length found at the start.
        const int64_t offset = s->playingOffset();
        const int64_t size = s->source().size();
        if (s->source().growing() && offset > 0 && size > 0 && position > 10)
            duration = std::max(duration, position * double(size) / double(offset));
        if (ended)
            position = duration;
    }
    m_duration = duration;
    return {position, duration, live ? 1.0 : 0.0, ended ? 1.0 : 0.0};
}

void Player::seek(double position)
{
    Session *s = m_session.get();
    if (!s || !s->source().canSeek())
        return;
    int64_t offset;
    if (auto *ring = dynamic_cast<RingSource *>(&s->source())) {
        offset = ring->offsetAt(ring->oldestTime() + std::max(0.0, position));
    } else {
        const int64_t size = s->source().size();
        if (m_duration <= 0 || size <= 0)
            return;
        offset = int64_t(std::clamp(position / m_duration, 0.0, 1.0) * double(size));
        offset -= offset % 188;
    }
    s->seekTo(offset);
}

void Player::goLive()
{
    Session *s = m_session.get();
    if (s && dynamic_cast<RingSource *>(&s->source()))
        s->seekTo(s->source().size());
}

}
