// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/satip_export.h>
#include <satip/tunerequest.h>

#include <QByteArrayView>
#include <QHostAddress>
#include <QList>
#include <QString>

#include <optional>

namespace satip {

// The tuner status a server reports in RTCP APP packets and in SDP
// "a=fmtp:33" lines (spec 3.5.7, 3.5.15, Appendix C and D).
struct SATIP_EXPORT SignalStatus
{
    int versionMajor = 0;
    int versionMinor = 0;
    std::optional<int> src; // only in the satellite format
    int fe = 0;
    int level = 0;   // 0-255
    bool lock = false;
    int quality = 0; // 0-15
    TuneRequest tuning; // what the frontend is tuned to, as far as reported
    std::optional<PidList> pids;

    double levelPercent() const { return level * 100.0 / 255.0; }
    double qualityPercent() const { return quality * 100.0 / 15.0; }

    // Parses "ver=1.0;src=1;tuner=...;pids=...". The tuner fields after
    // frequency depend on msys, so they are read per system.
    static std::optional<SignalStatus> fromFmtp(QStringView text, QString *error = nullptr);
};

// Finds the APP packet named "SES1" in a compound RTCP packet and returns its
// string, without padding.
SATIP_EXPORT std::optional<QByteArray> findSes1String(QByteArrayView compound);
SATIP_EXPORT std::optional<SignalStatus> parseRtcpSignalStatus(QByteArrayView compound);

struct SATIP_EXPORT SdpStream
{
    int streamId = -1;
    int port = 0;
    QHostAddress address;
    std::optional<int> ttl;
    bool playing = false; // a=sendonly; a=inactive otherwise
    QString fmtp;
    std::optional<SignalStatus> status;
};

// A DESCRIBE reply body.
struct SATIP_EXPORT SdpDescription
{
    QHostAddress origin;
    QList<int> frontends; // from "s=SatIPServer:1 <sat>[,<terr>[,<cable>]]"
    QList<SdpStream> streams;

    static std::optional<SdpDescription> parse(QByteArrayView sdp, QString *error = nullptr);
};

}
