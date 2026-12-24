// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/satip_export.h>
#include <satip/tunerequest.h>

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>

#include <optional>

namespace satip {

struct SATIP_EXPORT M3uEntry
{
    enum class Type { Rtsp, Rtp, Http, Other };

    std::optional<int> lcn;
    QString name;
    QString rawUrl; // as written in the list
    QUrl url;       // with a placeholder host replaced by the server's
    Type type = Type::Other;
    std::optional<TuneRequest> tune; // from the query, when it parses
    std::optional<int> streamId;     // rtsp://host/stream=<id>
    bool radio = false;              // radio="true" in the #EXTINF line, as Kodi reads it
};

// Extended M3U channel list (Appendix A). The spec says Latin-1, some servers
// send UTF-8; valid UTF-8 is read as UTF-8, anything else as Latin-1.
// Entries without a usable host ("rtsp://@#1/...", "rtsp:///...") get the
// host of serverUrl.
SATIP_EXPORT QList<M3uEntry> parseM3u(const QByteArray &data, const QUrl &serverUrl = {});

}
