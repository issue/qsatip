// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#import <AVFoundation/AVFoundation.h>

NS_ASSUME_NONNULL_BEGIN

/// One sound track of the stream.
@interface TsAudioTrack : NSObject
@property (nonatomic, readonly) NSInteger streamIndex;
/// Like "German · Dolby Digital 5.1".
@property (nonatomic, readonly) NSString *title;
/// Like "de"; empty when the stream doesn't say.
@property (nonatomic, readonly) NSString *language;
@end

/// A subtitle track: DVB subtitles, or a teletext subtitle page.
@interface TsSubtitleTrack : NSObject
@property (nonatomic, readonly) NSInteger trackId;
@property (nonatomic, readonly) NSString *title;
@property (nonatomic, readonly) NSString *language;
@end

/// Plays the core's live stream: FFmpeg reads and decodes it (with
/// VideoToolbox where it can), AVFoundation shows the picture in the layer
/// and plays the sound in sync with it.
@interface TsPlayer : NSObject

- (instancetype)initWithLayer:(AVSampleBufferDisplayLayer *)layer NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// Starts over with the stream that plays now.
- (void)restart;
- (void)stop;

@property (nonatomic) BOOL paused;

/// The language to pick, like "de"; nil for the system's languages.
@property (nonatomic, copy, nullable) NSString *preferredAudioLanguage;
- (void)selectAudioTrack:(NSInteger)streamIndex;
/// Called on the main thread when the tracks or the choice change.
@property (nonatomic, copy, nullable) void (^tracksChanged)(NSArray<TsAudioTrack *> *tracks, NSInteger selected);

/// Subtitles in this language come on by themselves; nil for none.
@property (nonatomic, copy, nullable) NSString *preferredSubtitleLanguage;
/// -1 turns them off.
- (void)selectSubtitleTrack:(NSInteger)trackId;
/// Called on the main thread; selected is -1 while they are off.
@property (nonatomic, copy, nullable) void (^subtitleTracksChanged)(NSArray<TsSubtitleTrack *> *tracks, NSInteger selected);

/// Subtitles show in this layer. Lay it over the picture, sized as videoSize.
@property (nonatomic, readonly) CALayer *subtitleLayer;
/// The picture's shape, with its pixel aspect; zero before the first picture.
@property (nonatomic, readonly) CGSize videoSize;
/// Called on the main thread when videoSize changes.
@property (nonatomic, copy, nullable) void (^videoSizeChanged)(CGSize size);

@end

NS_ASSUME_NONNULL_END
