// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/tsbuffer.h>

#include <QString>

#include <memory>

struct mpv_handle;

// Lets mpv read a live stream from a TsBuffer: "satip://<key>" URLs.
namespace MpvSource {

void install(mpv_handle *mpv);
// Returns the URL to load. mpv holds the buffer while it reads.
QString add(std::shared_ptr<satip::TsBuffer> buffer);

}
