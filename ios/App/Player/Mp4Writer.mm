// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#import "Mp4Writer.h"

#include "mp4.h"

@implementation Mp4Writer

+ (Mp4WriterResult)writeRecording:(NSString *)recording
                               to:(NSString *)target
                            title:(NSString *)title
                         progress:(BOOL (NS_NOESCAPE ^)(double))progress
{
    return Mp4WriterResult(player::writeMp4(recording.UTF8String, std::string(target.UTF8String), title.UTF8String,
                                            [&](double done) { return bool(progress(done)); }));
}

@end
