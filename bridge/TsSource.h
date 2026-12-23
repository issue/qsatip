// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The player's sources, and the live stream from the bridge.

#include "source.h"

#include <QSatipBridge.h>

class LiveSource : public TsSource
{
public:
    explicit LiveSource(qsatip::Stream stream) : m_stream(std::move(stream)) {}
    int read(uint8_t *data, int size, int timeoutMs) override
    {
        return m_stream.read(reinterpret_cast<char *>(data), size, timeoutMs);
    }
    void wake() override { m_stream.wake(); }

private:
    qsatip::Stream m_stream;
};
