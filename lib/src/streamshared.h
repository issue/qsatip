// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/stream.h>

#include <QMutex>

namespace satip {

// What the stream thread and the caller's thread share.
struct StreamShared
{
    explicit StreamShared(qsizetype bufferSize) : buffer(bufferSize) {}

    TsBuffer buffer;
    mutable QMutex mutex;
    StreamStatistics stats; // guarded by mutex
};

}
