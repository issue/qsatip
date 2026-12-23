// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#import "TsPlayer.h"

#import <UIKit/UIKit.h>

#include "QSatipBridge.h"
#include "TsSource.h"

// AVFoundation has an AVMediaType of its own.
#define AVMediaType FFMediaType
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}
#undef AVMediaType

#include <algorithm>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <vector>
#include <cmath>
#include <string>
#include <thread>

@interface TsAudioTrack ()
@property (nonatomic, readwrite) NSInteger streamIndex;
@property (nonatomic, readwrite) NSString *title;
@property (nonatomic, readwrite) NSString *language;
@end

@implementation TsAudioTrack
@end

@interface TsSubtitleTrack ()
@property (nonatomic, readwrite) NSInteger trackId;
@property (nonatomic, readwrite) NSString *title;
@property (nonatomic, readwrite) NSString *language;
@end

@implementation TsSubtitleTrack
@end

namespace {

using TracksHandler = void (^)(NSArray<TsAudioTrack *> *tracks, NSInteger selected);
using SubtitleTracksHandler = void (^)(NSArray<TsSubtitleTrack *> *tracks, NSInteger selected);
// A subtitle to show from a stream time on; nil clears.
using SubtitleHandler = void (^)(double at, id _Nullable image);
using SizeHandler = void (^)(CGSize size);

// What a session is told from outside, and whom it tells.
struct Setup
{
    bool paused = false;
    NSArray<NSString *> *languages;
    NSString *subtitleLanguage;
    TracksHandler tracksChanged;
    SubtitleTracksHandler subtitleTracksChanged;
    SubtitleHandler subtitle;
    SizeHandler videoSizeChanged;
};

// Track ids: the stream, and for teletext the page.
constexpr int trackId(int streamIndex, int page)
{
    return streamIndex << 16 | page;
}

// How much is queued before the clock starts, against network jitter.
constexpr double Preroll = 0.5;
// A jump in the timestamps larger than this starts the clock over.
constexpr double MaxJump = 3.0;
// The longest the clock waits for sound while pictures come in.
constexpr double SoundWait = 3.0;
// How far pictures may be queued ahead of the clock, past what the renderer
// asks for, so the sound behind them still comes in time.
constexpr double VideoAhead = 1.5;

CMTime cmTime(int64_t ts, AVRational tb)
{
    return CMTimeMake(ts * tb.num, tb.den);
}

double seconds(int64_t ts, AVRational tb)
{
    return ts * av_q2d(tb);
}

std::string videoInfo(const AVCodecContext *ctx)
{
    const char *codec = "";
    switch (ctx->codec_id) {
    case AV_CODEC_ID_MPEG2VIDEO:
        codec = "MPEG-2";
        break;
    case AV_CODEC_ID_H264:
        codec = "H.264";
        break;
    case AV_CODEC_ID_HEVC:
        codec = "HEVC";
        break;
    default:
        codec = avcodec_get_name(ctx->codec_id);
    }
    return std::to_string(ctx->width) + "\u00d7" + std::to_string(ctx->height) + " " + codec;
}

AVPixelFormat pickFormat(AVCodecContext *ctx, const AVPixelFormat *formats)
{
    for (const AVPixelFormat *f = formats; *f != AV_PIX_FMT_NONE; ++f) {
        if (*f == AV_PIX_FMT_VIDEOTOOLBOX)
            return *f;
    }
    return avcodec_default_get_format(ctx, formats);
}

// The colour description, so HD, UHD and HDR (PQ or HLG) look right.
void setColours(CVPixelBufferRef pixels, const AVFrame *frame)
{
    const bool hd = frame->height > 576;
    CFStringRef matrix = hd ? kCVImageBufferYCbCrMatrix_ITU_R_709_2 : kCVImageBufferYCbCrMatrix_ITU_R_601_4;
    switch (frame->colorspace) {
    case AVCOL_SPC_BT709:
        matrix = kCVImageBufferYCbCrMatrix_ITU_R_709_2;
        break;
    case AVCOL_SPC_BT2020_NCL:
    case AVCOL_SPC_BT2020_CL:
        matrix = kCVImageBufferYCbCrMatrix_ITU_R_2020;
        break;
    case AVCOL_SPC_BT470BG:
    case AVCOL_SPC_SMPTE170M:
        matrix = kCVImageBufferYCbCrMatrix_ITU_R_601_4;
        break;
    default:
        break;
    }
    CFStringRef primaries = hd ? kCVImageBufferColorPrimaries_ITU_R_709_2 : kCVImageBufferColorPrimaries_EBU_3213;
    switch (frame->color_primaries) {
    case AVCOL_PRI_BT709:
        primaries = kCVImageBufferColorPrimaries_ITU_R_709_2;
        break;
    case AVCOL_PRI_BT2020:
        primaries = kCVImageBufferColorPrimaries_ITU_R_2020;
        break;
    case AVCOL_PRI_BT470BG:
        primaries = kCVImageBufferColorPrimaries_EBU_3213;
        break;
    case AVCOL_PRI_SMPTE170M:
        primaries = kCVImageBufferColorPrimaries_SMPTE_C;
        break;
    default:
        break;
    }
    CFStringRef transfer = kCVImageBufferTransferFunction_ITU_R_709_2;
    if (frame->color_trc == AVCOL_TRC_SMPTE2084)
        transfer = kCVImageBufferTransferFunction_SMPTE_ST_2084_PQ;
    else if (frame->color_trc == AVCOL_TRC_ARIB_STD_B67)
        transfer = kCVImageBufferTransferFunction_ITU_R_2100_HLG;
    CVBufferSetAttachment(pixels, kCVImageBufferYCbCrMatrixKey, matrix, kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(pixels, kCVImageBufferColorPrimariesKey, primaries, kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(pixels, kCVImageBufferTransferFunctionKey, transfer, kCVAttachmentMode_ShouldPropagate);
}

// "deu", "ger" and the like as "de"; empty when unknown.
NSString *languageOf(const AVStream *st)
{
    const AVDictionaryEntry *tag = av_dict_get(st->metadata, "language", nullptr, 0);
    // "nar" marks narration, not a language.
    if (!tag || !*tag->value || strcasecmp(tag->value, "nar") == 0)
        return @"";
    NSString *code = [NSLocale canonicalLanguageIdentifierFromString:@(tag->value)];
    return code.length ? code : @"";
}

// An audio description for the blind, rather than the programme's sound.
bool describes(const AVStream *st)
{
    if (st->disposition & AV_DISPOSITION_VISUAL_IMPAIRED)
        return true;
    const AVDictionaryEntry *tag = av_dict_get(st->metadata, "language", nullptr, 0);
    return tag && strcasecmp(tag->value, "nar") == 0;
}

NSString *trackTitle(const AVStream *st, NSUInteger number)
{
    NSString *language = languageOf(st);
    NSString *name = language.length ? [NSLocale.currentLocale localizedStringForLanguageCode:language] : nil;
    NSMutableArray<NSString *> *parts = [NSMutableArray array];
    if (name.length)
        [parts addObject:name.capitalizedString];
    else if (!describes(st))
        [parts addObject:[NSString stringWithFormat:@"Track %lu", (unsigned long)number]];
    NSString *codec = nil;
    switch (st->codecpar->codec_id) {
    case AV_CODEC_ID_AC3:
        codec = @"Dolby Digital";
        break;
    case AV_CODEC_ID_EAC3:
        codec = @"Dolby Digital Plus";
        break;
    case AV_CODEC_ID_AAC:
    case AV_CODEC_ID_AAC_LATM:
        codec = @"AAC";
        break;
    case AV_CODEC_ID_MP2:
    case AV_CODEC_ID_MP3:
        codec = @"MPEG";
        break;
    default:
        break;
    }
    if (codec && st->codecpar->ch_layout.nb_channels >= 6)
        codec = [codec stringByAppendingString:@" 5.1"];
    if (describes(st))
        [parts addObject:@"Audio description"];
    if (codec)
        [parts addObject:codec];
    return [parts componentsJoinedByString:@" \u00b7 "];
}

// One stream from start to stop, read and decoded on a thread of its own.
class Session
{
public:
    Session(std::shared_ptr<TsSource> source, AVSampleBufferVideoRenderer *video, AVSampleBufferAudioRenderer *audio,
            AVSampleBufferRenderSynchronizer *sync, const Setup &setup)
        : m_input(std::move(source)), m_video(video), m_audio(audio), m_sync(sync), m_paused(setup.paused),
          m_setup(setup)
    {
        m_thread = std::thread([this] { run(); });
    }

    ~Session()
    {
        m_stop = true;
        m_input->wake();
        m_thread.join();
    }

    TsSource &source() const { return *m_input; }
    // Done on the session's thread, before the next packet.
    void seekTo(int64_t offset)
    {
        m_seekOffset = offset;
        m_input->wake();
    }
    // The end of a file was reached.
    bool ended() const { return m_ended; }
    // From the stream: the first timestamp and the length, in seconds; NAN
    // when unknown.
    double startTime() const { return m_startTime; }
    double duration() const { return m_duration; }
    // What plays now: its timestamp, and the byte offset it came from.
    double clock() const { return m_clockStarted ? CMTimeGetSeconds(m_sync.currentTime) : NAN; }
    int64_t playingOffset() const
    {
        const double now = clock();
        std::lock_guard lock(m_positionMutex);
        if (m_positions.empty())
            return -1;
        if (std::isnan(now))
            return m_positions.front().offset;
        int64_t offset = m_positions.front().offset;
        for (const Position &p : m_positions) {
            if (p.time > now)
                break;
            offset = p.offset;
        }
        return offset;
    }

    void selectAudio(int streamIndex) { m_wantAudio = streamIndex; }
    void selectSubtitles(int id) { m_wantSubtitles = id; }

    void setPaused(bool paused)
    {
        m_paused = paused;
        if (m_clockStarted)
            m_sync.rate = paused ? 0 : 1;
    }

private:
    void run();
    bool open();
    void close();
    AVCodecContext *openCodec(int index, bool video);
    int pickAudio() const;
    void switchAudio(int index);
    void reportTracks();
    void subtitleTracks(NSMutableArray<TsSubtitleTrack *> *tracks) const;
    void reportSubtitleTracks();
    void switchSubtitles(int id);
    void subtitlePacket(const AVPacket *packet);
    void postSubtitle(double at, id _Nullable image);
    void decode(AVCodecContext *ctx, const AVPacket *packet);
    void showVideo(AVFrame *frame);
    bool setUpDeinterlacer(const AVFrame *frame, AVRational tb);
    CVPixelBufferRef toPixelBuffer(const AVFrame *frame);
    void present(const AVFrame *frame, AVRational tb);
    void playAudio(AVFrame *frame);
    bool waitFor(id<AVQueuedSampleBufferRendering> renderer);
    void queued(double at);
    void startClock();
    void maybeStartClock();
    void startOver();

    static int readPacket(void *opaque, uint8_t *data, int size);
    static int64_t seekPacket(void *opaque, int64_t offset, int whence);
    static int interrupted(void *opaque);
    void seekBytes(int64_t offset);
    void notePosition(const AVPacket *packet);

    std::shared_ptr<TsSource> m_input;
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
    AVSampleBufferVideoRenderer *m_video;
    AVSampleBufferAudioRenderer *m_audio;
    AVSampleBufferRenderSynchronizer *m_sync;
    std::atomic<bool> m_paused;
    Setup m_setup;
    std::atomic<int> m_wantAudio{-1};
    // -2: no change wanted.
    std::atomic<int> m_wantSubtitles{-2};

    int m_subtitleId = -1;
    int m_subtitleIndex = -1;
    int m_teletextPage = 0;
    AVCodecContext *m_subtitleCtx = nullptr;
    std::unique_ptr<qsatip::TeletextSubtitles> m_teletext;
    std::vector<qsatip::TeletextSubtitles::Line> m_teletextLines;
    CGSize m_videoSize = CGSizeZero;
    std::atomic<bool> m_stop{false};
    std::thread m_thread;

    AVFormatContext *m_format = nullptr;
    AVCodecContext *m_videoCtx = nullptr;
    AVCodecContext *m_audioCtx = nullptr;
    int m_videoIndex = -1;
    int m_audioIndex = -1;

    SwsContext *m_sws = nullptr;
    CVPixelBufferPoolRef m_pool = nullptr;
    int m_poolWidth = 0;
    int m_poolHeight = 0;
    AVPixelFormat m_poolFormat = AV_PIX_FMT_NONE;

    AVFilterGraph *m_graph = nullptr;
    AVFilterContext *m_source = nullptr;
    AVFilterContext *m_sink = nullptr;
    int m_graphWidth = 0;
    int m_graphHeight = 0;
    int m_graphFormat = -1;
    AVFrame *m_download = av_frame_alloc();
    AVFrame *m_filtered = av_frame_alloc();

    SwrContext *m_swr = nullptr;
    AVChannelLayout m_swrLayout{};
    int m_swrFormat = -1;
    int m_swrRate = 0;
    CMAudioFormatDescriptionRef m_audioFormat = nullptr;

    // The clock, in stream seconds.
    std::atomic<bool> m_clockStarted{false};
    double m_start = NAN;
    // The first sound queued since the last start; for when no picture comes.
    double m_firstAudio = NAN;
    // The newest sound queued, while there is a picture too.
    double m_lastAudio = NAN;
    double m_last = NAN;
    bool m_reported = false;
};

int Session::readPacket(void *opaque, uint8_t *data, int size)
{
    auto *s = static_cast<Session *>(opaque);
    // A seek waits for no data: it is done before the next packet.
    while (!s->m_stop && s->m_seekOffset < 0) {
        const int n = s->m_input->read(data, size, 100);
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
    avfilter_graph_free(&m_graph);
    startOver();
    postSubtitle(-1, nil);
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

int Session::interrupted(void *opaque)
{
    return static_cast<Session *>(opaque)->m_stop ? 1 : 0;
}

void Session::run()
{
    if (open()) {
        AVPacket *packet = av_packet_alloc();
        for (;;) {
            const int64_t seekTo = m_seekOffset.exchange(-1);
            if (seekTo >= 0)
                seekBytes(seekTo);
            if (m_stop)
                break;
            if (av_read_frame(m_format, packet) < 0) {
                if (m_seekOffset >= 0)
                    continue;
                if (m_stop)
                    break;
                m_ended = true;
                if (!m_input->canSeek())
                    break;
                // At the end of a file: it can still go back.
                while (!m_stop && m_seekOffset < 0)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
            const int wantSubtitles = m_wantSubtitles.exchange(-2);
            if (wantSubtitles != -2 && wantSubtitles != m_subtitleId)
                switchSubtitles(wantSubtitles);
            const int want = m_wantAudio.exchange(-1);
            if (want >= 0 && want != m_audioIndex)
                switchAudio(want);
            if (packet->stream_index == (m_videoIndex >= 0 ? m_videoIndex : m_audioIndex))
                notePosition(packet);
            if (packet->stream_index == m_videoIndex)
                decode(m_videoCtx, packet);
            else if (packet->stream_index == m_audioIndex)
                decode(m_audioCtx, packet);
            else if (packet->stream_index == m_subtitleIndex)
                subtitlePacket(packet);
            av_packet_unref(packet);
        }
        av_packet_free(&packet);
    }
    close();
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
    if (avformat_find_stream_info(m_format, nullptr) < 0)
        return false;
    if (m_format->start_time != AV_NOPTS_VALUE)
        m_startTime = double(m_format->start_time) / AV_TIME_BASE;
    if (m_format->duration > 0)
        m_duration = double(m_format->duration) / AV_TIME_BASE;

    m_videoIndex = av_find_best_stream(m_format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    m_audioIndex = pickAudio();

    m_videoCtx = openCodec(m_videoIndex, true);
    m_audioCtx = openCodec(m_audioIndex, false);
    if (!m_videoCtx)
        m_videoIndex = -1;
    if (!m_audioCtx)
        m_audioIndex = -1;
    reportTracks();

    // Subtitles in the wanted language, if there are any.
    int subtitles = -1;
    if (m_setup.subtitleLanguage.length) {
        NSMutableArray<TsSubtitleTrack *> *tracks = [NSMutableArray array];
        subtitleTracks(tracks);
        for (TsSubtitleTrack *track in tracks) {
            if ([track.language isEqualToString:m_setup.subtitleLanguage]) {
                subtitles = int(track.trackId);
                break;
            }
        }
    }
    if (subtitles >= 0)
        switchSubtitles(subtitles);
    else
        reportSubtitleTracks();
    return m_videoCtx || m_audioCtx;
}

AVCodecContext *Session::openCodec(int index, bool video)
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
    if (video) {
        AVBufferRef *device = nullptr;
        if (av_hwdevice_ctx_create(&device, AV_HWDEVICE_TYPE_VIDEOTOOLBOX, nullptr, nullptr, 0) == 0) {
            ctx->hw_device_ctx = device;
            ctx->get_format = pickFormat;
        }
    }
    if (avcodec_open2(ctx, codec, nullptr) < 0)
        avcodec_free_context(&ctx);
    return ctx;
}

// The first track in a wanted language, audio description last.
int Session::pickAudio() const
{
    const int best = av_find_best_stream(m_format, AVMEDIA_TYPE_AUDIO, -1, m_videoIndex, nullptr, 0);
    for (NSString *wanted in m_setup.languages) {
        int found = -1;
        for (unsigned i = 0; i < m_format->nb_streams; ++i) {
            const AVStream *st = m_format->streams[i];
            if (st->codecpar->codec_type != AVMEDIA_TYPE_AUDIO || !avcodec_find_decoder(st->codecpar->codec_id))
                continue;
            if (![languageOf(st) isEqualToString:wanted])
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
    AVCodecContext *ctx = openCodec(index, false);
    if (!ctx)
        return;
    avcodec_free_context(&m_audioCtx);
    m_audioCtx = ctx;
    m_audioIndex = index;
    [m_audio flush];
    reportTracks();
}

void Session::reportTracks()
{
    NSMutableArray<TsAudioTrack *> *tracks = [NSMutableArray array];
    for (unsigned i = 0; i < m_format->nb_streams; ++i) {
        const AVStream *st = m_format->streams[i];
        if (st->codecpar->codec_type != AVMEDIA_TYPE_AUDIO || !avcodec_find_decoder(st->codecpar->codec_id))
            continue;
        TsAudioTrack *track = [[TsAudioTrack alloc] init];
        track.streamIndex = i;
        track.language = languageOf(st);
        track.title = trackTitle(st, tracks.count + 1);
        [tracks addObject:track];
    }
    const NSInteger selected = m_audioIndex;
    TracksHandler handler = m_setup.tracksChanged;
    if (handler)
        dispatch_async(dispatch_get_main_queue(), ^{
            handler(tracks, selected);
        });
}

void Session::subtitleTracks(NSMutableArray<TsSubtitleTrack *> *tracks) const
{
    for (unsigned i = 0; i < m_format->nb_streams; ++i) {
        const AVStream *st = m_format->streams[i];
        const AVCodecParameters *par = st->codecpar;
        const AVDictionaryEntry *tag = av_dict_get(st->metadata, "language", nullptr, 0);
        NSArray<NSString *> *codes = tag ? [@(tag->value) componentsSeparatedByString:@","] : @[];
        auto add = [&](int id, NSString *code, bool hearing, bool teletext) {
            NSString *language = code.length ? [NSLocale canonicalLanguageIdentifierFromString:code] : @"";
            NSString *name = language.length ? [NSLocale.currentLocale localizedStringForLanguageCode:language] : nil;
            NSMutableArray<NSString *> *parts = [NSMutableArray array];
            [parts addObject:name.length ? name.capitalizedString
                                         : [NSString stringWithFormat:@"Subtitles %lu", (unsigned long)tracks.count + 1]];
            if (hearing)
                [parts addObject:@"for the hard of hearing"];
            if (teletext)
                [parts addObject:[NSString stringWithFormat:@"Teletext %03X", id & 0xffff]];
            TsSubtitleTrack *track = [[TsSubtitleTrack alloc] init];
            track.trackId = id;
            track.language = language ?: @"";
            track.title = [parts componentsJoinedByString:@" \u00b7 "];
            [tracks addObject:track];
        };
        if (par->codec_id == AV_CODEC_ID_DVB_SUBTITLE) {
            add(trackId(int(i), 0), codes.firstObject, st->disposition & AV_DISPOSITION_HEARING_IMPAIRED, false);
        } else if (par->codec_id == AV_CODEC_ID_DVB_TELETEXT) {
            // Two bytes a page, as in the teletext descriptor: type and
            // magazine, then the page. Types 2 and 5 are subtitles.
            for (int k = 0; k + 1 < par->extradata_size; k += 2) {
                const int type = par->extradata[k] >> 3;
                if (type != 2 && type != 5)
                    continue;
                const int magazine = par->extradata[k] & 7;
                const int page = (magazine ? magazine : 8) << 8 | par->extradata[k + 1];
                add(trackId(int(i), page), k / 2 < int(codes.count) ? codes[k / 2] : nil, type == 5, true);
            }
        }
    }
}

void Session::reportSubtitleTracks()
{
    NSMutableArray<TsSubtitleTrack *> *tracks = [NSMutableArray array];
    subtitleTracks(tracks);
    const NSInteger selected = m_subtitleId;
    SubtitleTracksHandler handler = m_setup.subtitleTracksChanged;
    if (handler)
        dispatch_async(dispatch_get_main_queue(), ^{
            handler(tracks, selected);
        });
}

void Session::switchSubtitles(int id)
{
    avcodec_free_context(&m_subtitleCtx);
    m_teletext.reset();
    m_teletextLines.clear();
    m_subtitleId = -1;
    m_subtitleIndex = -1;
    postSubtitle(-1, nil);
    const int index = id >> 16;
    if (id >= 0 && unsigned(index) < m_format->nb_streams) {
        const AVCodecParameters *par = m_format->streams[index]->codecpar;
        if (par->codec_id == AV_CODEC_ID_DVB_SUBTITLE) {
            m_subtitleCtx = openCodec(index, false);
            if (m_subtitleCtx) {
                m_subtitleId = id;
                m_subtitleIndex = index;
            }
        } else if (par->codec_id == AV_CODEC_ID_DVB_TELETEXT) {
            m_teletext = std::make_unique<qsatip::TeletextSubtitles>();
            m_teletextPage = id & 0xffff;
            m_subtitleId = id;
            m_subtitleIndex = index;
        }
    }
    reportSubtitleTracks();
}

void Session::postSubtitle(double at, id _Nullable image)
{
    SubtitleHandler handler = m_setup.subtitle;
    if (handler)
        dispatch_async(dispatch_get_main_queue(), ^{
            handler(at, image);
        });
}

// DVB subtitles: palette bitmaps on a canvas that covers the picture.
id dvbImage(const AVSubtitle &sub, int width, int height)
{
    std::vector<uint32_t> pixels(size_t(width) * height, 0);
    bool any = false;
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
                // ARGB, not premultiplied; the bitmap wants it premultiplied.
                const uint32_t c = palette[rect->data[0][y * rect->linesize[0] + x]];
                const uint32_t a = c >> 24;
                if (!a)
                    continue;
                const uint32_t red = ((c >> 16) & 0xff) * a / 255, green = ((c >> 8) & 0xff) * a / 255,
                               blue = (c & 0xff) * a / 255;
                pixels[size_t(cy) * width + cx] = a << 24 | red << 16 | green << 8 | blue;
                any = true;
            }
        }
    }
    if (!any)
        return nil;
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(pixels.data(), width, height, 8, size_t(width) * 4, space,
                                             kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGImageRef image = ctx ? CGBitmapContextCreateImage(ctx) : nullptr;
    if (ctx)
        CGContextRelease(ctx);
    CGColorSpaceRelease(space);
    return image ? (__bridge_transfer id)image : nil;
}

UIColor *teletextColour(int colour)
{
    switch (colour) {
    case 1:
        return UIColor.systemRedColor;
    case 2:
        return UIColor.systemGreenColor;
    case 3:
        return UIColor.systemYellowColor;
    case 4:
        return UIColor.systemBlueColor;
    case 5:
        return UIColor.systemPinkColor;
    case 6:
        return UIColor.systemCyanColor;
    default:
        return UIColor.whiteColor;
    }
}

// Teletext subtitles drawn on a canvas of the picture's shape, at the bottom.
id teletextImage(const std::vector<qsatip::TeletextSubtitles::Line> &lines, CGSize videoSize)
{
    const CGFloat width = 1280;
    const CGFloat aspect = videoSize.width > 0 && videoSize.height > 0 ? videoSize.width / videoSize.height : 16.0 / 9;
    const CGSize canvas = CGSizeMake(width, std::round(width / aspect));
    UIGraphicsImageRendererFormat *format = [UIGraphicsImageRendererFormat preferredFormat];
    format.scale = 1;
    format.opaque = NO;
    UIGraphicsImageRenderer *renderer = [[UIGraphicsImageRenderer alloc] initWithSize:canvas format:format];
    UIImage *image = [renderer imageWithActions:^(UIGraphicsImageRendererContext *context) {
        UIFont *font = [UIFont systemFontOfSize:canvas.height / 15 weight:UIFontWeightSemibold];
        const CGFloat pad = font.pointSize * 0.3;
        CGFloat bottom = canvas.height * 0.94;
        for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
            NSString *text = @(it->text.c_str());
            if (!text)
                continue;
            NSDictionary *attributes = @{NSFontAttributeName: font, NSForegroundColorAttributeName: teletextColour(it->colour)};
            CGSize size = [text boundingRectWithSize:CGSizeMake(canvas.width * 0.9, CGFLOAT_MAX)
                                             options:NSStringDrawingUsesLineFragmentOrigin
                                          attributes:attributes
                                             context:nil].size;
            size = CGSizeMake(std::ceil(size.width), std::ceil(size.height));
            const CGRect box = CGRectMake((canvas.width - size.width) / 2 - pad, bottom - size.height - pad,
                                          size.width + 2 * pad, size.height + pad);
            [[UIColor colorWithWhite:0 alpha:0.75] setFill];
            [[UIBezierPath bezierPathWithRoundedRect:box cornerRadius:pad] fill];
            [text drawWithRect:CGRectMake(box.origin.x + pad, box.origin.y + pad / 2, size.width, size.height)
                       options:NSStringDrawingUsesLineFragmentOrigin
                    attributes:attributes
                       context:nil];
            bottom = box.origin.y - pad / 2;
        }
        (void)context;
    }];
    return image.CGImage ? (__bridge id)image.CGImage : nil;
}

void Session::subtitlePacket(const AVPacket *packet)
{
    const AVRational tb = m_format->streams[m_subtitleIndex]->time_base;
    const double at = packet->pts != AV_NOPTS_VALUE ? seconds(packet->pts, tb) : m_last;
    if (m_teletext) {
        m_teletext->feed(packet->data, packet->size);
        auto lines = m_teletext->lines(m_teletextPage);
        const bool same = lines.size() == m_teletextLines.size()
            && std::equal(lines.begin(), lines.end(), m_teletextLines.begin(), [](const auto &a, const auto &b) {
                   return a.text == b.text && a.colour == b.colour;
               });
        if (same)
            return;
        m_teletextLines = lines;
        postSubtitle(at, lines.empty() ? nil : teletextImage(lines, m_videoSize));
        return;
    }
    if (!m_subtitleCtx)
        return;
    AVSubtitle sub = {};
    int got = 0;
    if (avcodec_decode_subtitle2(m_subtitleCtx, &sub, &got, const_cast<AVPacket *>(packet)) < 0 || !got)
        return;
    const double start = at + sub.start_display_time / 1000.0;
    const int width = m_subtitleCtx->width > 0 ? m_subtitleCtx->width : 720;
    const int height = m_subtitleCtx->height > 0 ? m_subtitleCtx->height : 576;
    id image = dvbImage(sub, width, height);
    postSubtitle(start, image);
    if (image && sub.end_display_time > sub.start_display_time && sub.end_display_time != UINT32_MAX)
        postSubtitle(at + sub.end_display_time / 1000.0, nil);
    avsubtitle_free(&sub);
}

void Session::close()
{
    avcodec_free_context(&m_subtitleCtx);
    avcodec_free_context(&m_videoCtx);
    avcodec_free_context(&m_audioCtx);
    if (m_format) {
        AVIOContext *io = m_format->pb;
        avformat_close_input(&m_format);
        if (io) {
            av_freep(&io->buffer);
            avio_context_free(&io);
        }
    }
    sws_freeContext(m_sws);
    avfilter_graph_free(&m_graph);
    av_frame_free(&m_download);
    av_frame_free(&m_filtered);
    if (m_pool)
        CVPixelBufferPoolRelease(m_pool);
    swr_free(&m_swr);
    av_channel_layout_uninit(&m_swrLayout);
    if (m_audioFormat)
        CFRelease(m_audioFormat);
}

void Session::decode(AVCodecContext *ctx, const AVPacket *packet)
{
    if (avcodec_send_packet(ctx, packet) < 0)
        return;
    AVFrame *frame = av_frame_alloc();
    while (!m_stop && avcodec_receive_frame(ctx, frame) >= 0) {
        if (ctx == m_videoCtx)
            showVideo(frame);
        else
            playAudio(frame);
        av_frame_unref(frame);
    }
    av_frame_free(&frame);
}

// Blocks while the renderer has enough. False when stopping.
bool Session::waitFor(id<AVQueuedSampleBufferRendering> renderer)
{
    while (!m_stop && !renderer.readyForMoreMediaData) {
        // Pictures go on into the renderer until well ahead, which it takes.
        if (renderer == (id)m_video && !std::isnan(m_last)
            && (m_clockStarted ? m_last - CMTimeGetSeconds(m_sync.currentTime) < VideoAhead : m_last - m_start < SoundWait))
            break;
        // A stopped clock lets only a few frames in; that is the preroll then.
        // Sound can fill up before the first picture, as after a seek, where
        // it waits on the clock and the picture on the sound.
        if (!m_clockStarted && std::isnan(m_start))
            m_start = m_firstAudio;
        if (!m_clockStarted && !std::isnan(m_start))
            startClock();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return !m_stop;
}

void Session::startOver()
{
    m_sync.rate = 0;
    [m_video flush];
    [m_audio flush];
    m_clockStarted = false;
    m_start = NAN;
    m_firstAudio = NAN;
    m_lastAudio = NAN;
    m_last = NAN;
}

// Called with the time of every queued frame: starts the clock once enough
// is queued, and starts over on a jump in the timestamps.
void Session::queued(double at)
{
    if (!std::isnan(m_last) && std::fabs(at - m_last) > MaxJump)
        startOver();
    m_last = at;
    if (std::isnan(m_start))
        m_start = at;
    maybeStartClock();
}

// Once the picture and the sound are both queued a little ahead.
void Session::maybeStartClock()
{
    if (m_clockStarted || std::isnan(m_start) || std::isnan(m_last) || m_last - m_start < Preroll)
        return;
    const bool sound = m_videoIndex < 0 || m_audioIndex < 0
        || (!std::isnan(m_lastAudio) && m_lastAudio - m_firstAudio >= Preroll);
    if (sound || m_last - m_start >= SoundWait)
        startClock();
}

void Session::startClock()
{
    // On some channels the sound sent with a picture is for up to a few
    // seconds earlier; the clock starts that much earlier, or all sound is late.
    if (m_videoIndex >= 0 && !std::isnan(m_lastAudio))
        m_start = std::min(m_start, m_lastAudio - Preroll);
    m_clockStarted = true;
    [m_sync setRate:m_paused ? 0 : 1 time:CMTimeMakeWithSeconds(m_start, 90000)];
}

void Session::showVideo(AVFrame *frame)
{
    frame->pts = frame->best_effort_timestamp;
    if (frame->pts == AV_NOPTS_VALUE)
        return;
    const AVRational tb = m_format->streams[m_videoIndex]->time_base;
    if (!(frame->flags & AV_FRAME_FLAG_INTERLACED)) {
        present(frame, tb);
        return;
    }

    // Interlaced (most SD, and 1080i): bwdif on the CPU, one picture per
    // field. VideoToolbox frames come down to memory for it first.
    AVFrame *input = frame;
    if (frame->format == AV_PIX_FMT_VIDEOTOOLBOX) {
        if (av_hwframe_transfer_data(m_download, frame, 0) < 0) {
            present(frame, tb);
            return;
        }
        av_frame_copy_props(m_download, frame);
        input = m_download;
    }
    if (!setUpDeinterlacer(input, tb)) {
        av_frame_unref(m_download);
        present(frame, tb);
        return;
    }
    if (av_buffersrc_add_frame_flags(m_source, input, AV_BUFFERSRC_FLAG_KEEP_REF) >= 0) {
        const AVRational outTb = av_buffersink_get_time_base(m_sink);
        while (!m_stop && av_buffersink_get_frame(m_sink, m_filtered) >= 0) {
            if (m_filtered->pts != AV_NOPTS_VALUE)
                present(m_filtered, outTb);
            av_frame_unref(m_filtered);
        }
    }
    av_frame_unref(m_download);
}

bool Session::setUpDeinterlacer(const AVFrame *frame, AVRational tb)
{
    if (m_graph && m_graphWidth == frame->width && m_graphHeight == frame->height
        && m_graphFormat == frame->format)
        return true;
    avfilter_graph_free(&m_graph);
    m_graph = avfilter_graph_alloc();
    char args[256];
    snprintf(args, sizeof args, "video_size=%dx%d:pix_fmt=%d:time_base=%d/%d:pixel_aspect=%d/%d", frame->width,
             frame->height, frame->format, tb.num, tb.den, std::max(frame->sample_aspect_ratio.num, 1),
             std::max(frame->sample_aspect_ratio.den, 1));
    AVFilterContext *bwdif = nullptr;
    const bool ok = avfilter_graph_create_filter(&m_source, avfilter_get_by_name("buffer"), "in", args, nullptr, m_graph) >= 0
        && avfilter_graph_create_filter(&bwdif, avfilter_get_by_name("bwdif"), "bwdif", "mode=send_field:deint=interlaced",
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
    return true;
}

// Copies a decoded picture into a pixel buffer the layer can show: NV12, or
// P010 for 10 bit.
CVPixelBufferRef Session::toPixelBuffer(const AVFrame *frame)
{
    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(AVPixelFormat(frame->format));
    const bool deep = desc && desc->comp[0].depth > 8;
    const AVPixelFormat target = deep ? AV_PIX_FMT_P010LE : AV_PIX_FMT_NV12;
    if (!m_pool || m_poolWidth != frame->width || m_poolHeight != frame->height || m_poolFormat != target) {
        if (m_pool)
            CVPixelBufferPoolRelease(m_pool);
        m_pool = nullptr;
        NSDictionary *attributes = @{
            (id)kCVPixelBufferPixelFormatTypeKey: @(deep ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange
                                                         : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange),
            (id)kCVPixelBufferWidthKey: @(frame->width),
            (id)kCVPixelBufferHeightKey: @(frame->height),
            (id)kCVPixelBufferIOSurfacePropertiesKey: @{},
        };
        CVPixelBufferPoolCreate(nullptr, nullptr, (__bridge CFDictionaryRef)attributes, &m_pool);
        m_poolWidth = frame->width;
        m_poolHeight = frame->height;
        m_poolFormat = target;
    }
    m_sws = sws_getCachedContext(m_sws, frame->width, frame->height, AVPixelFormat(frame->format), frame->width,
                                 frame->height, target, SWS_BILINEAR, nullptr, nullptr, nullptr);
    CVPixelBufferRef pixels = nullptr;
    if (!m_pool || !m_sws || CVPixelBufferPoolCreatePixelBuffer(nullptr, m_pool, &pixels) != kCVReturnSuccess)
        return nullptr;
    CVPixelBufferLockBaseAddress(pixels, 0);
    uint8_t *planes[2] = {static_cast<uint8_t *>(CVPixelBufferGetBaseAddressOfPlane(pixels, 0)),
                          static_cast<uint8_t *>(CVPixelBufferGetBaseAddressOfPlane(pixels, 1))};
    int strides[2] = {int(CVPixelBufferGetBytesPerRowOfPlane(pixels, 0)),
                      int(CVPixelBufferGetBytesPerRowOfPlane(pixels, 1))};
    sws_scale(m_sws, frame->data, frame->linesize, 0, frame->height, planes, strides);
    CVPixelBufferUnlockBaseAddress(pixels, 0);
    return pixels;
}

void Session::present(const AVFrame *frame, AVRational tb)
{
    CVPixelBufferRef pixels = frame->format == AV_PIX_FMT_VIDEOTOOLBOX
        ? CVPixelBufferRetain(reinterpret_cast<CVPixelBufferRef>(frame->data[3]))
        : toPixelBuffer(frame);
    if (!pixels)
        return;

    // SD is 4:3 or 16:9 from 720 wide pixels; the layer needs to know.
    const AVRational sar = frame->sample_aspect_ratio;
    if (sar.num > 0 && sar.den > 0) {
        NSDictionary *aspect = @{
            (id)kCVImageBufferPixelAspectRatioHorizontalSpacingKey: @(sar.num),
            (id)kCVImageBufferPixelAspectRatioVerticalSpacingKey: @(sar.den),
        };
        CVBufferSetAttachment(pixels, kCVImageBufferPixelAspectRatioKey, (__bridge CFDictionaryRef)aspect,
                              kCVAttachmentMode_ShouldPropagate);
    }
    setColours(pixels, frame);

    const CGFloat ratio = sar.num > 0 && sar.den > 0 ? CGFloat(sar.num) / sar.den : 1;
    const CGSize size = CGSizeMake(std::round(frame->width * ratio), frame->height);
    if (!CGSizeEqualToSize(size, m_videoSize)) {
        m_videoSize = size;
        SizeHandler handler = m_setup.videoSizeChanged;
        if (handler)
            dispatch_async(dispatch_get_main_queue(), ^{
                handler(size);
            });
    }

    CMVideoFormatDescriptionRef format = nullptr;
    CMSampleBufferRef sample = nullptr;
    CMSampleTimingInfo timing = {kCMTimeInvalid, cmTime(frame->pts, tb), kCMTimeInvalid};
    if (CMVideoFormatDescriptionCreateForImageBuffer(nullptr, pixels, &format) == noErr)
        CMSampleBufferCreateReadyWithImageBuffer(nullptr, pixels, format, &timing, &sample);
    CVPixelBufferRelease(pixels);
    if (format)
        CFRelease(format);
    if (!sample)
        return;

    if (m_video.status == AVQueuedSampleBufferRenderingStatusFailed || m_video.requiresFlushToResumeDecoding)
        [m_video flush];
    if (waitFor(m_video)) {
        queued(seconds(frame->pts, tb));
        [m_video enqueueSampleBuffer:sample];
    }
    CFRelease(sample);

    if (!m_reported && m_clockStarted) {
        m_reported = true;
        std::string info = videoInfo(m_videoCtx);
        if (frame->color_trc == AVCOL_TRC_SMPTE2084)
            info += " HDR10";
        else if (frame->color_trc == AVCOL_TRC_ARIB_STD_B67)
            info += " HLG";
        dispatch_async(dispatch_get_main_queue(), ^{
            qsatip::videoStarted(info);
        });
    }
}

void Session::playAudio(AVFrame *frame)
{
    const int64_t ts = frame->best_effort_timestamp;
    if (ts == AV_NOPTS_VALUE || frame->nb_samples <= 0)
        return;

    // Stereo float for AVFoundation, whatever comes in.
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
        if (m_swrRate != frame->sample_rate && m_audioFormat) {
            CFRelease(m_audioFormat);
            m_audioFormat = nullptr;
        }
        m_swrRate = frame->sample_rate;
    }
    if (!m_audioFormat) {
        AudioStreamBasicDescription asbd = {};
        asbd.mSampleRate = m_swrRate;
        asbd.mFormatID = kAudioFormatLinearPCM;
        asbd.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
        asbd.mBytesPerPacket = 8;
        asbd.mFramesPerPacket = 1;
        asbd.mBytesPerFrame = 8;
        asbd.mChannelsPerFrame = 2;
        asbd.mBitsPerChannel = 32;
        if (CMAudioFormatDescriptionCreate(nullptr, &asbd, 0, nullptr, 0, nullptr, nullptr, &m_audioFormat) != noErr)
            return;
    }

    const int capacity = swr_get_out_samples(m_swr, frame->nb_samples);
    const size_t bytes = size_t(capacity) * 8;
    CMBlockBufferRef block = nullptr;
    if (CMBlockBufferCreateWithMemoryBlock(nullptr, nullptr, bytes, nullptr, nullptr, 0, bytes,
                                           kCMBlockBufferAssureMemoryNowFlag, &block) != noErr)
        return;
    char *out = nullptr;
    CMBlockBufferGetDataPointer(block, 0, nullptr, nullptr, &out);
    uint8_t *outPlanes[1] = {reinterpret_cast<uint8_t *>(out)};
    const int samples = swr_convert(m_swr, outPlanes, capacity, frame->extended_data, frame->nb_samples);
    if (samples <= 0) {
        CFRelease(block);
        return;
    }

    const AVRational tb = m_format->streams[m_audioIndex]->time_base;
    CMSampleBufferRef sample = nullptr;
    CMAudioSampleBufferCreateReadyWithPacketDescriptions(nullptr, block, m_audioFormat, samples, cmTime(ts, tb),
                                                         nullptr, &sample);
    CFRelease(block);
    if (!sample)
        return;
    if (waitFor(m_audio)) {
        // With a picture, the video sets the clock.
        if (m_videoIndex < 0)
            queued(seconds(ts, tb));
        else if (std::isnan(m_firstAudio))
            m_firstAudio = seconds(ts, tb);
        [m_audio enqueueSampleBuffer:sample];
        if (m_videoIndex >= 0) {
            m_lastAudio = seconds(ts, tb);
            maybeStartClock();
        }
    }
    CFRelease(sample);

    if (m_videoIndex < 0 && !m_reported && m_clockStarted) {
        m_reported = true;
        dispatch_async(dispatch_get_main_queue(), ^{
            qsatip::videoStarted("radio");
        });
    }
}

}

// A subtitle waiting for its time.
@interface TsSubtitleEvent : NSObject
@property (nonatomic) double at;
@property (nonatomic, nullable) id image;
@end

@implementation TsSubtitleEvent
@end

@implementation TsPlayer {
    AVSampleBufferDisplayLayer *_layer;
    AVSampleBufferAudioRenderer *_audio;
    AVSampleBufferRenderSynchronizer *_sync;
    // Sessions start and stop here, so the main thread never waits on one.
    dispatch_queue_t _queue;
    Session *_session;
    // The session that reports, so an old one's late report is dropped.
    NSInteger _generation;
    NSMutableArray<TsSubtitleEvent *> *_subtitles;
    id _clockObserver;
    NSTimer *_progressTimer;
}

- (instancetype)initWithLayer:(AVSampleBufferDisplayLayer *)layer
{
    self = [super init];
    if (self) {
        _layer = layer;
        _audio = [[AVSampleBufferAudioRenderer alloc] init];
        _sync = [[AVSampleBufferRenderSynchronizer alloc] init];
        [_sync addRenderer:layer.sampleBufferRenderer];
        [_sync addRenderer:_audio];
        _queue = dispatch_queue_create("qsatip.player", DISPATCH_QUEUE_SERIAL);
        _subtitleLayer = [CALayer layer];
        _subtitleLayer.contentsGravity = kCAGravityResize;
        _subtitles = [NSMutableArray array];
        __weak TsPlayer *weakSelf = self;
        _clockObserver = [_sync addPeriodicTimeObserverForInterval:CMTimeMake(1, 10)
                                                             queue:dispatch_get_main_queue()
                                                        usingBlock:^(CMTime time) {
                                                            [weakSelf showSubtitlesAt:CMTimeGetSeconds(time)];
                                                        }];
        _progressTimer = [NSTimer scheduledTimerWithTimeInterval:0.5 repeats:YES block:^(NSTimer *) {
            [weakSelf updateProgress];
        }];
    }
    return self;
}

// Reads where the session is on its queue, then reports on the main thread.
- (void)updateProgress
{
    if (_mode == TsPlayerModeNone || _mode == TsPlayerModeLive)
        return;
    const NSInteger generation = _generation;
    dispatch_async(_queue, ^{
        Session *s = self->_session;
        if (!s)
            return;
        double position = 0, duration = 0;
        BOOL live = NO;
        const BOOL ended = s->ended();
        if (auto *ring = dynamic_cast<RingSource *>(&s->source())) {
            const double oldest = ring->oldestTime();
            const double newest = ring->newestTime();
            const int64_t offset = s->playingOffset();
            const double at = offset >= 0 ? ring->timeOf(offset) : newest;
            duration = std::max(0.0, newest - oldest);
            position = std::clamp(at - oldest, 0.0, duration);
            live = newest - at < 4;
        } else {
            const double start = s->startTime();
            const double clock = s->clock();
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
        dispatch_async(dispatch_get_main_queue(), ^{
            if (self->_generation != generation)
                return;
            self->_position = position;
            self->_duration = duration;
            self->_live = live;
            self->_ended = ended;
            if (self.progressChanged)
                self.progressChanged();
        });
    });
}

- (void)seekTo:(double)position
{
    dispatch_async(_queue, ^{
        Session *s = self->_session;
        if (!s || !s->source().canSeek())
            return;
        int64_t offset;
        if (auto *ring = dynamic_cast<RingSource *>(&s->source())) {
            offset = ring->offsetAt(ring->oldestTime() + std::max(0.0, position));
        } else {
            const double duration = self->_duration;
            const int64_t size = s->source().size();
            if (duration <= 0 || size <= 0)
                return;
            offset = int64_t(std::clamp(position / duration, 0.0, 1.0) * double(size));
            offset -= offset % 188;
        }
        s->seekTo(offset);
    });
    _position = position;
    _ended = NO;
}

- (void)skip:(double)seconds
{
    [self seekTo:std::clamp(_position + seconds, 0.0, std::max(0.0, _duration))];
}

- (void)goLive
{
    dispatch_async(_queue, ^{
        Session *s = self->_session;
        if (s && dynamic_cast<RingSource *>(&s->source()))
            s->seekTo(s->source().size());
    });
    _position = _duration;
    _live = YES;
}

// For the timeshift ring: about 16 Mbit/s, at most a quarter of the free space.
- (int64_t)ringCapacity
{
    if (_timeshiftMinutes <= 0)
        return 0;
    const int64_t wanted = int64_t(_timeshiftMinutes) * 60 * 2 * 1024 * 1024;
    NSDictionary *attributes = [NSFileManager.defaultManager attributesOfFileSystemForPath:NSTemporaryDirectory() error:nil];
    const int64_t free = [attributes[NSFileSystemFreeSize] longLongValue];
    const int64_t capacity = std::min(wanted, free / 4);
    return capacity >= 64 * 1024 * 1024 ? capacity : 0;
}

- (void)dealloc
{
    [_progressTimer invalidate];
    [_sync removeTimeObserver:_clockObserver];
    dispatch_sync(_queue, ^{
        delete _session;
        _session = nullptr;
    });
}

// Shows the newest subtitle that is due.
- (void)showSubtitlesAt:(double)now
{
    TsSubtitleEvent *due = nil;
    while (_subtitles.count) {
        TsSubtitleEvent *event = _subtitles.firstObject;
        // Far ahead: the clock started over, so it would never come.
        if (event.at > now && event.at - now < 30)
            break;
        due = event;
        [_subtitles removeObjectAtIndex:0];
    }
    if (due)
        [self setSubtitleImage:due.image];
}

- (void)setSubtitleImage:(nullable id)image
{
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _subtitleLayer.contents = image;
    [CATransaction commit];
}

- (void)addSubtitle:(nullable id)image at:(double)at
{
    if (at < 0) {
        [_subtitles removeAllObjects];
        [self setSubtitleImage:nil];
        return;
    }
    TsSubtitleEvent *event = [[TsSubtitleEvent alloc] init];
    event.at = at;
    event.image = image;
    NSUInteger i = _subtitles.count;
    while (i > 0 && _subtitles[i - 1].at > at)
        --i;
    [_subtitles insertObject:event atIndex:i];
}

- (void)restart
{
    qsatip::Stream stream = qsatip::currentStream();
    std::shared_ptr<TsSource> source;
    if (stream.valid()) {
        const int64_t capacity = [self ringCapacity];
        NSString *path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"timeshift.ts"];
        source = std::make_shared<LiveSource>(stream);
        if (capacity > 0)
            source = std::make_shared<RingSource>(source, path.UTF8String, capacity);
    }
    [self startSession:source mode:dynamic_cast<RingSource *>(source.get()) ? TsPlayerModeTimeshift : TsPlayerModeLive];
}

- (void)playFile:(NSString *)path growing:(BOOL)growing
{
    auto file = std::make_shared<FileSource>(path.UTF8String, growing);
    [self startSession:file->isOpen() ? file : nullptr mode:TsPlayerModeFile];
}

- (void)startSession:(std::shared_ptr<TsSource>)source mode:(TsPlayerMode)mode
{
    _mode = source ? mode : TsPlayerModeNone;
    _position = 0;
    _duration = 0;
    _live = mode == TsPlayerModeTimeshift;
    _ended = NO;
    NSMutableArray<NSString *> *languages = [NSMutableArray array];
    if (_preferredAudioLanguage.length)
        [languages addObject:_preferredAudioLanguage];
    for (NSString *language in NSLocale.preferredLanguages) {
        NSString *code = [NSLocale localeWithLocaleIdentifier:language].languageCode;
        if (code.length && ![languages containsObject:code])
            [languages addObject:code];
    }
    const NSInteger generation = ++_generation;
    __weak TsPlayer *weakSelf = self;
    Setup setup;
    setup.paused = _paused;
    setup.languages = languages;
    setup.subtitleLanguage = _preferredSubtitleLanguage;
    setup.tracksChanged = ^(NSArray<TsAudioTrack *> *tracks, NSInteger selected) {
        TsPlayer *player = weakSelf;
        if (player && player->_generation == generation && player.tracksChanged)
            player.tracksChanged(tracks, selected);
    };
    setup.subtitleTracksChanged = ^(NSArray<TsSubtitleTrack *> *tracks, NSInteger selected) {
        TsPlayer *player = weakSelf;
        if (player && player->_generation == generation && player.subtitleTracksChanged)
            player.subtitleTracksChanged(tracks, selected);
    };
    setup.subtitle = ^(double at, id image) {
        TsPlayer *player = weakSelf;
        if (player && player->_generation == generation)
            [player addSubtitle:image at:at];
    };
    setup.videoSizeChanged = ^(CGSize size) {
        TsPlayer *player = weakSelf;
        if (!player || player->_generation != generation)
            return;
        player->_videoSize = size;
        if (player.videoSizeChanged)
            player.videoSizeChanged(size);
    };
    [self clearReports];
    dispatch_async(_queue, ^{
        [self endSession];
        if (source)
            self->_session = new Session(source, self->_layer.sampleBufferRenderer, self->_audio, self->_sync, setup);
    });
    if (_progressChanged)
        _progressChanged();
}

- (void)clearReports
{
    if (_tracksChanged)
        _tracksChanged(@[], -1);
    if (_subtitleTracksChanged)
        _subtitleTracksChanged(@[], -1);
    [self addSubtitle:nil at:-1];
}

- (void)selectSubtitleTrack:(NSInteger)trackId
{
    dispatch_async(_queue, ^{
        if (self->_session)
            self->_session->selectSubtitles(int(trackId));
    });
}
- (void)selectAudioTrack:(NSInteger)streamIndex
{
    dispatch_async(_queue, ^{
        if (self->_session)
            self->_session->selectAudio(int(streamIndex));
    });
}

- (void)stop
{
    ++_generation;
    _mode = TsPlayerModeNone;
    if (_progressChanged)
        _progressChanged();
    [self clearReports];
    dispatch_async(_queue, ^{
        [self endSession];
    });
}

// On the queue.
- (void)endSession
{
    delete _session;
    _session = nullptr;
    _sync.rate = 0;
    [_layer.sampleBufferRenderer flushWithRemovalOfDisplayedImage:YES completionHandler:nil];
    [_audio flush];
}

- (void)setPaused:(BOOL)paused
{
    _paused = paused;
    dispatch_async(_queue, ^{
        if (self->_session)
            self->_session->setPaused(paused);
    });
}

@end
