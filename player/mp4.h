// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <string>

namespace player {

enum class Mp4Result {
    Done,
    Stopped,
    NoSpace,
    // For the drive: FAT32 takes no files over 4 GB.
    TooLarge,
    // The channel's video isn't H.264 or H.265.
    Unsupported,
    Failed,
};

// Writes a recording, with all its parts, into an MP4 file. The video is
// copied as it is; sound other than AAC is converted to AAC. Subtitles and
// teletext are left out. fd is an open, empty file, and stays open.
// progress gets 0 to 1 and returns false to stop.
Mp4Result writeMp4(const std::string &recording, int fd, const std::string &title,
                   const std::function<bool(double)> &progress);
// The same into a new file; a file that isn't complete is deleted.
Mp4Result writeMp4(const std::string &recording, const std::string &target, const std::string &title,
                   const std::function<bool(double)> &progress);

}
