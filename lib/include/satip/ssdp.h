// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/satip_export.h>

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>

#include <optional>

namespace satip {

inline constexpr char kSatIpServerUrn[] = "urn:ses-com:device:SatIPServer:1";

// One SSDP datagram (spec 3.3, UPnP Device Architecture 1.1).
struct SATIP_EXPORT SsdpMessage
{
    enum class Kind { Notify, SearchResponse, SearchRequest };
    enum class NotifyType { None, Alive, ByeBye, Update };

    Kind kind = Kind::Notify;
    NotifyType notifyType = NotifyType::None;

    QString target; // NT for NOTIFY, ST for search requests and responses
    QString usn;
    QString uuid; // from USN, lower case
    QString location;
    QString server;
    int maxAge = -1;
    std::optional<quint32> bootId;
    std::optional<quint32> nextBootId;
    std::optional<quint32> configId;
    std::optional<int> deviceId;
    std::optional<quint16> searchPort;

    // Header names are lower case.
    QList<QPair<QByteArray, QByteArray>> headers;
    QByteArray header(const QByteArray &lowerCaseName) const;

    // True for the messages that announce a SAT>IP server, as opposed to the
    // root device and uuid announcements that come with them.
    bool isSatIpServer() const;
};

SATIP_EXPORT std::optional<SsdpMessage> parseSsdpMessage(const QByteArray &datagram);

// M-SEARCH for SAT>IP servers. MX is always included, servers ignore a
// multicast search without it.
SATIP_EXPORT QByteArray buildSearchRequest(int mx = 2, const QByteArray &userAgent = {});

}
