// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#import "TsPlayer.h"

#import <AudioToolbox/AudioToolbox.h>
#import <UIKit/UIKit.h>

#include "QSatipBridge.h"
#include "TsSource.h"

// AVFoundation has an AVMediaType of its own.
#define AVMediaType FFMediaType
// FFmpeg's doc comments don't match all of its declarations.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdocumentation"
#pragma clang diagnostic ignored "-Wdocumentation-html"
#include "session.h"
#include "sound.h"
extern "C" {
#include <libavutil/pixdesc.h>
}
#pragma clang diagnostic pop
#undef AVMediaType

#include <mach/mach_time.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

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

@interface TsPlayer ()
- (void)reportGeneration:(NSInteger)generation videoSize:(CGSize)size;
- (void)reportGeneration:(NSInteger)generation started:(const std::string &)info;
- (void)reportGeneration:(NSInteger)generation subtitle:(nullable id)image;
- (void)reportGeneration:(NSInteger)generation
             audioTracks:(NSArray<TsAudioTrack *> *)tracks
                selected:(NSInteger)selected;
- (void)reportGeneration:(NSInteger)generation
          subtitleTracks:(NSArray<TsSubtitleTrack *> *)tracks
                selected:(NSInteger)selected;
@end

namespace {

// The language's name in the phone's language, from an ISO 639-2 code.
NSString *languageName(const std::string &code)
{
    if (code.empty())
        return nil;
    NSString *name = [NSLocale.currentLocale localizedStringForLanguageCode:@(code.c_str())];
    return name.length ? name.capitalizedString : nil;
}

// Seconds from now until a host time, negative when it has passed.
double secondsUntil(uint64_t hostTime)
{
    static const mach_timebase_info_data_t base = [] {
        mach_timebase_info_data_t info;
        mach_timebase_info(&info);
        return info;
    }();
    const uint64_t now = mach_absolute_time();
    const double ticks = hostTime >= now ? double(hostTime - now) : -double(now - hostTime);
    return ticks * base.numer / base.denom / 1e9;
}

// The sound through Core Audio's RemoteIO unit, which converts from the
// stream's rate to the device's.
class AudioUnitSound : public player::Sound
{
public:
    ~AudioUnitSound() override { close(); }

    bool open(int rate) override
    {
        close();
        AudioComponentDescription description = {kAudioUnitType_Output, kAudioUnitSubType_RemoteIO,
                                                  kAudioUnitManufacturer_Apple, 0, 0};
        AudioComponent component = AudioComponentFindNext(nullptr, &description);
        if (!component || AudioComponentInstanceNew(component, &m_unit) != noErr)
            return false;
        AudioStreamBasicDescription format = {};
        format.mSampleRate = rate;
        format.mFormatID = kAudioFormatLinearPCM;
        format.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
        format.mChannelsPerFrame = 2;
        format.mBitsPerChannel = 32;
        format.mFramesPerPacket = 1;
        format.mBytesPerFrame = 8;
        format.mBytesPerPacket = 8;
        AURenderCallbackStruct callback = {render, this};
        if (AudioUnitSetProperty(m_unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format,
                                 sizeof format)
                != noErr
            || AudioUnitSetProperty(m_unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0,
                                    &callback, sizeof callback)
                != noErr
            || AudioUnitInitialize(m_unit) != noErr) {
            AudioComponentInstanceDispose(m_unit);
            m_unit = nullptr;
            return false;
        }
        m_rate = rate;
        m_latency = AVAudioSession.sharedInstance.outputLatency;
        m_frames = 0;
        m_running = false;
        return true;
    }

    void close() override
    {
        if (!m_unit)
            return;
        AudioOutputUnitStop(m_unit);
        AudioUnitUninitialize(m_unit);
        AudioComponentInstanceDispose(m_unit);
        m_unit = nullptr;
        m_running = false;
    }

    bool isOpen() const override { return m_unit; }

    void start() override
    {
        if (m_unit && !m_running) {
            // AirPlay and Bluetooth take longer than the speaker.
            m_latency = AVAudioSession.sharedInstance.outputLatency;
            m_running = AudioOutputUnitStart(m_unit) == noErr;
        }
    }

    void pause() override
    {
        if (m_unit && m_running) {
            AudioOutputUnitStop(m_unit);
            m_running = false;
        }
    }

protected:
    bool timestamp(int64_t &frame, double &when, bool &running) const override
    {
        std::lock_guard lock(m_markMutex);
        if (m_markWhen <= 0)
            return false;
        frame = m_markFrame;
        when = m_markWhen;
        running = m_running;
        return true;
    }

private:
    static OSStatus render(void *self, AudioUnitRenderActionFlags *, const AudioTimeStamp *time, UInt32, UInt32 frames,
                           AudioBufferList *data)
    {
        auto *sound = static_cast<AudioUnitSound *>(self);
        // The first frame of this buffer is heard at its host time, after
        // the output's latency.
        if (time->mFlags & kAudioTimeStampHostTimeValid) {
            std::lock_guard lock(sound->m_markMutex);
            sound->m_markFrame = sound->m_frames;
            sound->m_markWhen = player::now() + secondsUntil(time->mHostTime) + sound->m_latency;
        }
        sound->fill(static_cast<float *>(data->mBuffers[0].mData), int(frames));
        sound->m_frames += frames;
        return noErr;
    }

    AudioComponentInstance m_unit = nullptr;
    std::atomic<bool> m_running{false};
    std::atomic<double> m_latency{0};
    int64_t m_frames = 0;
    mutable std::mutex m_markMutex;
    int64_t m_markFrame = 0;
    double m_markWhen = 0;
};

// Teletext subtitles, read by the bridge's decoder.
class Teletext : public player::TeletextReader
{
public:
    void feed(const uint8_t *data, int size) override { m_subtitles.feed(data, size); }
    std::vector<player::TextLine> lines(int page) const override
    {
        std::vector<player::TextLine> out;
        for (const auto &line : m_subtitles.lines(page))
            out.push_back({line.text, line.colour});
        return out;
    }

private:
    qsatip::TeletextSubtitles m_subtitles;
};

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
id teletextImage(const std::vector<player::TextLine> &lines, CGSize videoSize)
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

// DVB subtitles: the player's premultiplied canvas as an image.
id dvbImage(const player::Subtitle &sub)
{
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(const_cast<uint32_t *>(sub.pixels.data()), size_t(sub.width),
                                             size_t(sub.height), 8, size_t(sub.width) * 4, space,
                                             kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGImageRef image = ctx ? CGBitmapContextCreateImage(ctx) : nullptr;
    if (ctx)
        CGContextRelease(ctx);
    CGColorSpaceRelease(space);
    return image ? (__bridge_transfer id)image : nil;
}

// What the shared player draws on and reports to: the layer, and the
// TsPlayer for the session that runs now.
class Host : public player::Host
{
public:
    Host(TsPlayer *owner, AVSampleBufferDisplayLayer *layer) : m_owner(owner), m_layer(layer) {}

    ~Host() override
    {
        if (m_pool)
            CVPixelBufferPoolRelease(m_pool);
        sws_freeContext(m_sws);
    }

    // Reports of a session that has been replaced are dropped.
    std::atomic<NSInteger> generation{0};

    void flush()
    {
        [m_layer.sampleBufferRenderer flushWithRemovalOfDisplayedImage:YES completionHandler:nil];
        std::lock_guard lock(m_sizeMutex);
        m_videoSize = CGSizeZero;
    }

    std::unique_ptr<player::Sound> makeSound() override { return std::make_unique<AudioUnitSound>(); }

    bool drawsHardwareFrames() const override { return true; }

    // At the picture's time: the layer shows it at once.
    void draw(const AVFrame *frame) override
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

        CMVideoFormatDescriptionRef format = nullptr;
        CMSampleBufferRef sample = nullptr;
        CMSampleTimingInfo timing = {kCMTimeInvalid, kCMTimeZero, kCMTimeInvalid};
        if (CMVideoFormatDescriptionCreateForImageBuffer(nullptr, pixels, &format) == noErr)
            CMSampleBufferCreateReadyWithImageBuffer(nullptr, pixels, format, &timing, &sample);
        CVPixelBufferRelease(pixels);
        if (format)
            CFRelease(format);
        if (!sample)
            return;
        CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(sample, true);
        if (attachments && CFArrayGetCount(attachments) > 0) {
            auto *first = (CFMutableDictionaryRef)CFArrayGetValueAtIndex(attachments, 0);
            CFDictionarySetValue(first, kCMSampleAttachmentKey_DisplayImmediately, kCFBooleanTrue);
        }
        AVSampleBufferVideoRenderer *renderer = m_layer.sampleBufferRenderer;
        if (renderer.status == AVQueuedSampleBufferRenderingStatusFailed || renderer.requiresFlushToResumeDecoding)
            [renderer flush];
        [renderer enqueueSampleBuffer:sample];
        CFRelease(sample);
    }

    void videoSize(int width, int height) override
    {
        const CGSize size = CGSizeMake(width, height);
        {
            std::lock_guard lock(m_sizeMutex);
            m_videoSize = size;
        }
        const NSInteger g = generation;
        TsPlayer *owner = m_owner;
        dispatch_async(dispatch_get_main_queue(), ^{
            [owner reportGeneration:g videoSize:size];
        });
    }

    void started(const std::string &info) override
    {
        // A copy: the block runs after the caller's string is gone.
        const std::string text = info;
        const NSInteger g = generation;
        TsPlayer *owner = m_owner;
        dispatch_async(dispatch_get_main_queue(), ^{
            [owner reportGeneration:g started:text];
        });
    }

    void failed(const std::string &message) override { qsatip::playerLog(message); }

    void tracks(const std::vector<player::AudioTrack> &tracks, int selected) override
    {
        NSMutableArray<TsAudioTrack *> *list = [NSMutableArray array];
        for (const player::AudioTrack &t : tracks) {
            TsAudioTrack *track = [[TsAudioTrack alloc] init];
            track.streamIndex = t.id;
            track.language = @(t.language.c_str());
            NSMutableArray<NSString *> *parts = [NSMutableArray array];
            NSString *name = languageName(t.language);
            [parts addObject:name ?: [NSString stringWithFormat:@"Track %lu", (unsigned long)list.count + 1]];
            if (!t.detail.empty())
                [parts addObject:@(t.detail.c_str())];
            track.title = [parts componentsJoinedByString:@" \u00b7 "];
            [list addObject:track];
        }
        const NSInteger g = generation;
        TsPlayer *owner = m_owner;
        dispatch_async(dispatch_get_main_queue(), ^{
            [owner reportGeneration:g audioTracks:list selected:selected];
        });
    }

    std::unique_ptr<player::TeletextReader> makeTeletext() override { return std::make_unique<Teletext>(); }

    void subtitleTracks(const std::vector<player::SubtitleTrack> &tracks, int selected) override
    {
        NSMutableArray<TsSubtitleTrack *> *list = [NSMutableArray array];
        for (const player::SubtitleTrack &t : tracks) {
            TsSubtitleTrack *track = [[TsSubtitleTrack alloc] init];
            track.trackId = t.id;
            track.language = @(t.language.c_str());
            NSMutableArray<NSString *> *parts = [NSMutableArray array];
            NSString *name = languageName(t.language);
            [parts addObject:name ?: [NSString stringWithFormat:@"Subtitles %lu", (unsigned long)list.count + 1]];
            if (t.hearingImpaired)
                [parts addObject:@"for the hard of hearing"];
            [parts addObject:t.page ? [NSString stringWithFormat:@"Teletext %x", t.page] : @"DVB"];
            track.title = [parts componentsJoinedByString:@" \u00b7 "];
            [list addObject:track];
        }
        const NSInteger g = generation;
        TsPlayer *owner = m_owner;
        dispatch_async(dispatch_get_main_queue(), ^{
            [owner reportGeneration:g subtitleTracks:list selected:selected];
        });
    }

    // At the subtitle's time.
    void subtitle(const player::Subtitle &sub) override
    {
        id image = nil;
        if (!sub.pixels.empty()) {
            image = dvbImage(sub);
        } else if (!sub.lines.empty()) {
            CGSize size;
            {
                std::lock_guard lock(m_sizeMutex);
                size = m_videoSize;
            }
            image = teletextImage(sub.lines, size);
        }
        const NSInteger g = generation;
        TsPlayer *owner = m_owner;
        dispatch_async(dispatch_get_main_queue(), ^{
            [owner reportGeneration:g subtitle:image];
        });
    }

private:
    // Copies a picture FFmpeg decoded into a pixel buffer the layer can
    // show: NV12, or P010 for 10 bit.
    CVPixelBufferRef toPixelBuffer(const AVFrame *frame)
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

    __weak TsPlayer *m_owner;
    AVSampleBufferDisplayLayer *m_layer;
    std::mutex m_sizeMutex;
    CGSize m_videoSize = CGSizeZero;
    CVPixelBufferPoolRef m_pool = nullptr;
    int m_poolWidth = 0;
    int m_poolHeight = 0;
    AVPixelFormat m_poolFormat = AV_PIX_FMT_NONE;
    SwsContext *m_sws = nullptr;
};

void logToApp(const char *message)
{
    qsatip::playerLog(message);
}

}

@implementation TsPlayer {
    std::unique_ptr<Host> _host;
    std::unique_ptr<player::Player> _player;
    // Sessions start and stop here, so the main thread never waits on one.
    dispatch_queue_t _queue;
    NSInteger _generation;
    NSTimer *_progressTimer;
}

- (instancetype)initWithLayer:(AVSampleBufferDisplayLayer *)layer
{
    self = [super init];
    if (self) {
        player::setLogger(logToApp);
        _host = std::make_unique<Host>(self, layer);
        _player = std::make_unique<player::Player>(_host.get());
        _queue = dispatch_queue_create("qsatip.player", DISPATCH_QUEUE_SERIAL);
        _languages = @[];
        _videoShown = YES;
        _subtitleLayer = [CALayer layer];
        _subtitleLayer.contentsGravity = kCAGravityResize;
        __weak TsPlayer *weakSelf = self;
        _progressTimer = [NSTimer scheduledTimerWithTimeInterval:0.5 repeats:YES block:^(NSTimer *) {
            [weakSelf updateProgress];
        }];
    }
    return self;
}

- (void)dealloc
{
    [_progressTimer invalidate];
    dispatch_sync(_queue, ^{
        _player.reset();
    });
}

// Reads where the session is on its queue, then reports on the main thread.
- (void)updateProgress
{
    if (_mode == TsPlayerModeNone || _mode == TsPlayerModeLive)
        return;
    const NSInteger generation = _generation;
    dispatch_async(_queue, ^{
        const std::array<double, 4> p = self->_player->progress();
        dispatch_async(dispatch_get_main_queue(), ^{
            if (self->_generation != generation)
                return;
            self->_position = p[0];
            self->_duration = p[1];
            self->_live = p[2] != 0;
            self->_ended = p[3] != 0;
            if (self.progressChanged)
                self.progressChanged();
        });
    });
}

- (void)seekTo:(double)position
{
    dispatch_async(_queue, ^{
        self->_player->seek(position);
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
        self->_player->goLive();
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
    player::Options options;
    for (NSString *language in _languages)
        options.languages.push_back(language.UTF8String);
    if (_preferredSubtitleLanguage.length)
        options.subtitleLanguage = _preferredSubtitleLanguage.UTF8String;
    options.hardware = AV_HWDEVICE_TYPE_VIDEOTOOLBOX;
    const NSInteger generation = ++_generation;
    [self clearReports];
    dispatch_async(_queue, ^{
        self->_player->stop();
        self->_host->flush();
        self->_host->generation = generation;
        if (source)
            self->_player->play(source, options);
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
    [self setSubtitleImage:nil];
}

- (void)reportGeneration:(NSInteger)generation started:(const std::string &)info
{
    if (generation == _generation)
        qsatip::videoStarted(info);
}

- (void)reportGeneration:(NSInteger)generation videoSize:(CGSize)size
{
    if (generation != _generation)
        return;
    _videoSize = size;
    if (_videoSizeChanged)
        _videoSizeChanged(size);
}

- (void)reportGeneration:(NSInteger)generation subtitle:(nullable id)image
{
    if (generation == _generation)
        [self setSubtitleImage:image];
}

- (void)reportGeneration:(NSInteger)generation
             audioTracks:(NSArray<TsAudioTrack *> *)tracks
                selected:(NSInteger)selected
{
    if (generation == _generation && _tracksChanged)
        _tracksChanged(tracks, selected);
}

- (void)reportGeneration:(NSInteger)generation
          subtitleTracks:(NSArray<TsSubtitleTrack *> *)tracks
                selected:(NSInteger)selected
{
    if (generation == _generation && _subtitleTracksChanged)
        _subtitleTracksChanged(tracks, selected);
}

- (void)setSubtitleImage:(nullable id)image
{
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _subtitleLayer.contents = image;
    [CATransaction commit];
}

- (void)selectSubtitleTrack:(NSInteger)trackId
{
    dispatch_async(_queue, ^{
        self->_player->selectSubtitles(int(trackId));
    });
}

- (void)selectAudioTrack:(NSInteger)streamIndex
{
    dispatch_async(_queue, ^{
        self->_player->selectAudio(int(streamIndex));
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
        self->_player->stop();
        self->_host->flush();
    });
}

- (void)setPaused:(BOOL)paused
{
    _paused = paused;
    dispatch_async(_queue, ^{
        self->_player->setPaused(paused);
    });
}

- (void)setVideoShown:(BOOL)shown
{
    if (shown == _videoShown)
        return;
    _videoShown = shown;
    dispatch_async(_queue, ^{
        self->_player->setVideo(shown);
    });
}

@end
