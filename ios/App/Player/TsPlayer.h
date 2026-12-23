// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#import <AVFoundation/AVFoundation.h>

NS_ASSUME_NONNULL_BEGIN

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

@end

NS_ASSUME_NONNULL_END
