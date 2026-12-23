// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/satip_export.h>

#include <QByteArrayView>
#include <QString>
#include <QStringList>

namespace satip {

// The text/parameters body of 400, 403 and 503 replies (spec 3.5.14).
struct SATIP_EXPORT ErrorParameters
{
    QString checkSyntax;    // 400 "Check-Syntax:"
    QStringList outOfRange; // 403 "Out-of-Range:", attribute names
    QStringList noMore;     // 503 "No-More:", e.g. "sessions", "frontends", "pids"
};

SATIP_EXPORT ErrorParameters parseErrorParameters(QByteArrayView body);

struct SATIP_EXPORT Error
{
    enum class Kind {
        None,
        Network,
        Timeout,
        Protocol,           // the reply did not parse
        BadRequest,         // 400
        Forbidden,          // 403, usually a value out of range
        NotFound,           // 404
        NotEnoughBandwidth, // 453
        SessionNotFound,    // 454, set up again
        ServiceUnavailable, // 503, try another server
        Status,             // any other non-2xx status
    };

    Kind kind = Kind::None;
    int status = 0; // RTSP or HTTP status, 0 when there was no reply
    QString message;
    ErrorParameters parameters;

    bool isError() const { return kind != Kind::None; }

    // Maps a status code and its body to an error; None for 2xx.
    static Error fromStatus(int status, const QString &reason, QByteArrayView body = {});
};

}
