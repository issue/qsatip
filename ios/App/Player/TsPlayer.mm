// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#import "TsPlayer.h"

#include "QSatipBridge.h"

// AVFoundation has an AVMediaType of its own.
#define AVMediaType FFMediaType
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}
#undef AVMediaType

#include <atomic>
#include <cmath>
#include <string>
#include <thread>

namespace {

// How much is queued before the clock starts, against network jitter.
constexpr double Preroll = 0.5;
// A jump in the timestamps larger than this starts the clock over.
constexpr double MaxJump = 3.0;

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

// One stream from start to stop, read and decoded on a thread of its own.
class Session
{
public:
    Session(qsatip::Stream stream, AVSampleBufferVideoRenderer *video, AVSampleBufferAudioRenderer *audio,
            AVSampleBufferRenderSynchronizer *sync, bool paused)
        : m_stream(std::move(stream)), m_video(video), m_audio(audio), m_sync(sync), m_paused(paused)
    {
        m_thread = std::thread([this] { run(); });
    }

    ~Session()
    {
        m_stop = true;
        m_stream.wake();
        m_thread.join();
    }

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
    void decode(AVCodecContext *ctx, const AVPacket *packet);
    void showVideo(AVFrame *frame);
    void playAudio(AVFrame *frame);
    bool waitFor(id<AVQueuedSampleBufferRendering> renderer);
    void queued(double at);
    void startClock();
    void startOver();

    static int readPacket(void *opaque, uint8_t *data, int size);
    static int interrupted(void *opaque);

    qsatip::Stream m_stream;
    AVSampleBufferVideoRenderer *m_video;
    AVSampleBufferAudioRenderer *m_audio;
    AVSampleBufferRenderSynchronizer *m_sync;
    std::atomic<bool> m_paused;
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

    SwrContext *m_swr = nullptr;
    AVChannelLayout m_swrLayout{};
    int m_swrFormat = -1;
    int m_swrRate = 0;
    CMAudioFormatDescriptionRef m_audioFormat = nullptr;

    // The clock, in stream seconds.
    std::atomic<bool> m_clockStarted{false};
    double m_start = NAN;
    double m_last = NAN;
    bool m_reported = false;
};

int Session::readPacket(void *opaque, uint8_t *data, int size)
{
    auto *s = static_cast<Session *>(opaque);
    while (!s->m_stop) {
        const int n = s->m_stream.read(reinterpret_cast<char *>(data), size, 100);
        if (n > 0)
            return n;
    }
    return AVERROR_EOF;
}

int Session::interrupted(void *opaque)
{
    return static_cast<Session *>(opaque)->m_stop ? 1 : 0;
}

void Session::run()
{
    if (open()) {
        AVPacket *packet = av_packet_alloc();
        while (!m_stop && av_read_frame(m_format, packet) >= 0) {
            if (packet->stream_index == m_videoIndex)
                decode(m_videoCtx, packet);
            else if (packet->stream_index == m_audioIndex)
                decode(m_audioCtx, packet);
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
    AVIOContext *io = avio_alloc_context(ioBuffer, ioSize, 0, this, readPacket, nullptr, nullptr);
    m_format = avformat_alloc_context();
    m_format->pb = io;
    m_format->flags |= AVFMT_FLAG_CUSTOM_IO;
    m_format->interrupt_callback = {interrupted, this};

    AVDictionary *options = nullptr;
    av_dict_set(&options, "analyzeduration", "1500000", 0);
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

    m_videoIndex = av_find_best_stream(m_format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    m_audioIndex = av_find_best_stream(m_format, AVMEDIA_TYPE_AUDIO, -1, m_videoIndex, nullptr, 0);

    auto openCodec = [this](int index, bool video) -> AVCodecContext * {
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
    };
    m_videoCtx = openCodec(m_videoIndex, true);
    m_audioCtx = openCodec(m_audioIndex, false);
    if (!m_videoCtx)
        m_videoIndex = -1;
    if (!m_audioCtx)
        m_audioIndex = -1;
    return m_videoCtx || m_audioCtx;
}

void Session::close()
{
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
        // A stopped clock lets only a few frames in; that is the preroll then.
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
    if (!m_clockStarted && at - m_start >= Preroll)
        startClock();
}

void Session::startClock()
{
    m_clockStarted = true;
    [m_sync setRate:m_paused ? 0 : 1 time:CMTimeMakeWithSeconds(m_start, 90000)];
}

void Session::showVideo(AVFrame *frame)
{
    const int64_t ts = frame->best_effort_timestamp;
    if (ts == AV_NOPTS_VALUE)
        return;

    CVPixelBufferRef pixels = nullptr;
    if (frame->format == AV_PIX_FMT_VIDEOTOOLBOX) {
        pixels = CVPixelBufferRetain(reinterpret_cast<CVPixelBufferRef>(frame->data[3]));
    } else {
        if (!m_pool || m_poolWidth != frame->width || m_poolHeight != frame->height) {
            if (m_pool)
                CVPixelBufferPoolRelease(m_pool);
            m_pool = nullptr;
            NSDictionary *attributes = @{
                (id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange),
                (id)kCVPixelBufferWidthKey: @(frame->width),
                (id)kCVPixelBufferHeightKey: @(frame->height),
                (id)kCVPixelBufferIOSurfacePropertiesKey: @{},
            };
            CVPixelBufferPoolCreate(nullptr, nullptr, (__bridge CFDictionaryRef)attributes, &m_pool);
            m_poolWidth = frame->width;
            m_poolHeight = frame->height;
        }
        m_sws = sws_getCachedContext(m_sws, frame->width, frame->height, AVPixelFormat(frame->format),
                                     frame->width, frame->height, AV_PIX_FMT_NV12, SWS_BILINEAR, nullptr,
                                     nullptr, nullptr);
        if (!m_pool || !m_sws || CVPixelBufferPoolCreatePixelBuffer(nullptr, m_pool, &pixels) != kCVReturnSuccess)
            return;
        CVPixelBufferLockBaseAddress(pixels, 0);
        uint8_t *planes[2] = {static_cast<uint8_t *>(CVPixelBufferGetBaseAddressOfPlane(pixels, 0)),
                              static_cast<uint8_t *>(CVPixelBufferGetBaseAddressOfPlane(pixels, 1))};
        int strides[2] = {int(CVPixelBufferGetBytesPerRowOfPlane(pixels, 0)),
                          int(CVPixelBufferGetBytesPerRowOfPlane(pixels, 1))};
        sws_scale(m_sws, frame->data, frame->linesize, 0, frame->height, planes, strides);
        CVPixelBufferUnlockBaseAddress(pixels, 0);
    }

    // SD is 4:3 or 16:9 from 720 wide pixels; the layer needs to know.
    const AVRational sar = av_guess_sample_aspect_ratio(m_format, m_format->streams[m_videoIndex], frame);
    if (sar.num > 0 && sar.den > 0) {
        NSDictionary *aspect = @{
            (id)kCVImageBufferPixelAspectRatioHorizontalSpacingKey: @(sar.num),
            (id)kCVImageBufferPixelAspectRatioVerticalSpacingKey: @(sar.den),
        };
        CVBufferSetAttachment(pixels, kCVImageBufferPixelAspectRatioKey, (__bridge CFDictionaryRef)aspect,
                              kCVAttachmentMode_ShouldPropagate);
    }
    const bool hd = frame->colorspace == AVCOL_SPC_BT709 || frame->height > 576;
    CVBufferSetAttachment(pixels, kCVImageBufferYCbCrMatrixKey,
                          hd ? kCVImageBufferYCbCrMatrix_ITU_R_709_2 : kCVImageBufferYCbCrMatrix_ITU_R_601_4,
                          kCVAttachmentMode_ShouldPropagate);

    CMVideoFormatDescriptionRef format = nullptr;
    CMSampleBufferRef sample = nullptr;
    const AVRational tb = m_format->streams[m_videoIndex]->time_base;
    CMSampleTimingInfo timing = {kCMTimeInvalid, cmTime(ts, tb), kCMTimeInvalid};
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
        queued(seconds(ts, tb));
        [m_video enqueueSampleBuffer:sample];
    }
    CFRelease(sample);

    if (!m_reported && m_clockStarted) {
        m_reported = true;
        const std::string info = videoInfo(m_videoCtx);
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
        [m_audio enqueueSampleBuffer:sample];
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

@implementation TsPlayer {
    AVSampleBufferDisplayLayer *_layer;
    AVSampleBufferAudioRenderer *_audio;
    AVSampleBufferRenderSynchronizer *_sync;
    // Sessions start and stop here, so the main thread never waits on one.
    dispatch_queue_t _queue;
    Session *_session;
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
    }
    return self;
}

- (void)dealloc
{
    dispatch_sync(_queue, ^{
        delete _session;
        _session = nullptr;
    });
}

- (void)restart
{
    qsatip::Stream stream = qsatip::currentStream();
    const bool paused = _paused;
    dispatch_async(_queue, ^{
        [self endSession];
        if (stream.valid())
            self->_session = new Session(stream, self->_layer.sampleBufferRenderer, self->_audio, self->_sync, paused);
    });
}

- (void)stop
{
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
