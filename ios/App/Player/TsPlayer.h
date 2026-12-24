// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#import <AVFoundation/AVFoundation.h>

NS_ASSUME_NONNULL_BEGIN

/// One sound track of the stream.
@interface TsAudioTrack : NSObject
@property (nonatomic, readonly) NSInteger streamIndex;
/// Like "German · Dolby Digital 5.1".
@property (nonatomic, readonly) NSString *title;
/// ISO 639-2, like "deu"; empty when the stream doesn't say.
@property (nonatomic, readonly) NSString *language;
@end

/// A subtitle track: DVB subtitles, or a teletext subtitle page.
@interface TsSubtitleTrack : NSObject
@property (nonatomic, readonly) NSInteger trackId;
@property (nonatomic, readonly) NSString *title;
/// ISO 639-2, like "deu".
@property (nonatomic, readonly) NSString *language;
@end

typedef NS_ENUM(NSInteger, TsPlayerMode) {
    TsPlayerModeNone,
    /// The live stream, as it comes.
    TsPlayerModeLive,
    /// The live stream through the timeshift ring: it can pause and go back.
    TsPlayerModeTimeshift,
    TsPlayerModeFile,
};

/// Plays the core's live stream or a recording with the player the apps
/// share: FFmpeg reads and decodes it (with VideoToolbox where it can), the
/// layer shows each picture at its time, and Core Audio plays the sound.
@interface TsPlayer : NSObject

- (instancetype)initWithLayer:(AVSampleBufferDisplayLayer *)layer NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// Starts over with the stream that plays now.
- (void)restart;
/// A TS file; growing for a recording that still runs.
- (void)playFile:(NSString *)path growing:(BOOL)growing;
- (void)stop;

@property (nonatomic) BOOL paused;

/// How many minutes of live TV are kept to go back in; 0 turns timeshift
/// off. Applies from the next restart.
@property (nonatomic) NSInteger timeshiftMinutes;

@property (nonatomic, readonly) TsPlayerMode mode;
/// On a timeline in seconds: a file from its start; timeshift from the oldest
/// second kept, with the live edge at the end.
@property (nonatomic, readonly) double position;
@property (nonatomic, readonly) double duration;
/// Timeshift is at most a few seconds behind live.
@property (nonatomic, readonly) BOOL live;
/// A file played to its end.
@property (nonatomic, readonly) BOOL ended;
/// Called on the main thread about twice a second while something plays.
@property (nonatomic, copy, nullable) void (^progressChanged)(void);

- (void)seekTo:(double)position;
- (void)skip:(double)seconds;
/// Timeshift: back to the live edge.
- (void)goLive;

/// Sound languages in order of preference, ISO 639-2 like "deu". Applies
/// from the next restart.
@property (nonatomic, copy) NSArray<NSString *> *languages;
- (void)selectAudioTrack:(NSInteger)streamIndex;
/// Called on the main thread when the tracks or the choice change.
@property (nonatomic, copy, nullable) void (^tracksChanged)(NSArray<TsAudioTrack *> *tracks, NSInteger selected);

/// Subtitles in this language (ISO 639-2) come on by themselves; nil for none.
@property (nonatomic, copy, nullable) NSString *preferredSubtitleLanguage;
/// -1 turns them off.
- (void)selectSubtitleTrack:(NSInteger)trackId;
/// Called on the main thread; selected is -1 while they are off.
@property (nonatomic, copy, nullable) void (^subtitleTracksChanged)(NSArray<TsSubtitleTrack *> *tracks, NSInteger selected);

/// Off while nothing shows the picture, as in the background without
/// Picture in Picture: only the sound plays, and no video is decoded.
@property (nonatomic) BOOL videoShown;

/// Subtitles show in this layer. Lay it over the picture, sized as videoSize.
@property (nonatomic, readonly) CALayer *subtitleLayer;
/// The picture's shape, with its pixel aspect; zero before the first picture.
@property (nonatomic, readonly) CGSize videoSize;
/// Called on the main thread when videoSize changes.
@property (nonatomic, copy, nullable) void (^videoSizeChanged)(CGSize size);

@end

NS_ASSUME_NONNULL_END
