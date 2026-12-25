// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// The same as player::Mp4Result in player/mp4.h.
typedef NS_ENUM(NSInteger, Mp4WriterResult) {
    Mp4WriterResultDone,
    Mp4WriterResultStopped,
    Mp4WriterResultNoSpace,
    Mp4WriterResultTooLarge,
    Mp4WriterResultUnsupported,
    Mp4WriterResultFailed,
};

@interface Mp4Writer : NSObject
/// Takes a while. progress gets 0 to 1 and returns NO to stop.
+ (Mp4WriterResult)writeRecording:(NSString *)recording
                               to:(NSString *)target
                            title:(NSString *)title
                         progress:(BOOL (NS_NOESCAPE ^)(double))progress;
@end

NS_ASSUME_NONNULL_END
