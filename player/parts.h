// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

// A long recording is cut into several files where a drive takes no larger
// ones: Name.ts, Name_part2.ts and so on. Joined they are the whole stream.
// Returns the path of part n, from 1; file is the first one.
inline std::string partPath(const std::string &file, int n)
{
    if (n < 2)
        return file;
    const size_t slash = file.find_last_of("/\\");
    size_t dot = file.rfind('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
        dot = file.size();
    return file.substr(0, dot) + "_part" + std::to_string(n) + file.substr(dot);
}
