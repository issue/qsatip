// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/ssdp.h>

namespace satip {

namespace {

std::optional<quint32> toUInt(const QByteArray &value)
{
    bool ok = false;
    const quint32 v = value.trimmed().toUInt(&ok);
    return ok ? std::optional<quint32>(v) : std::nullopt;
}

int parseMaxAge(const QByteArray &cacheControl)
{
    // "max-age=1800", also "max-age = 1800" or with other directives.
    for (const QByteArray &directive : cacheControl.split(',')) {
        const qsizetype eq = directive.indexOf('=');
        if (eq < 0 || directive.left(eq).trimmed().toLower() != "max-age")
            continue;
        bool ok = false;
        const int v = directive.mid(eq + 1).trimmed().toInt(&ok);
        if (ok && v >= 0)
            return v;
    }
    return -1;
}

QString uuidFromUsn(const QString &usn)
{
    if (!usn.startsWith(QLatin1String("uuid:"), Qt::CaseInsensitive))
        return {};
    QString uuid = usn.mid(5);
    const qsizetype end = uuid.indexOf(QLatin1String("::"));
    if (end >= 0)
        uuid.truncate(end);
    return uuid.trimmed().toLower();
}

}

QByteArray SsdpMessage::header(const QByteArray &lowerCaseName) const
{
    for (const auto &[name, value] : headers) {
        if (name == lowerCaseName)
            return value;
    }
    return {};
}

bool SsdpMessage::isSatIpServer() const
{
    return target.compare(QLatin1String(kSatIpServerUrn), Qt::CaseInsensitive) == 0;
}

std::optional<SsdpMessage> parseSsdpMessage(const QByteArray &datagram)
{
    QList<QByteArray> lines = datagram.split('\n');
    if (lines.isEmpty())
        return std::nullopt;

    SsdpMessage msg;
    const QByteArray startLine = lines.takeFirst().trimmed();
    const QList<QByteArray> start = startLine.split(' ');
    if (start.size() < 2)
        return std::nullopt;

    if (start[0] == "NOTIFY") {
        msg.kind = SsdpMessage::Kind::Notify;
    } else if (start[0] == "M-SEARCH") {
        msg.kind = SsdpMessage::Kind::SearchRequest;
    } else if (start[0].startsWith("HTTP/")) {
        if (start[1] != "200")
            return std::nullopt;
        msg.kind = SsdpMessage::Kind::SearchResponse;
    } else {
        return std::nullopt;
    }

    for (const QByteArray &raw : lines) {
        const QByteArray line = raw.trimmed();
        if (line.isEmpty())
            break;
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0)
            continue;
        msg.headers.append({line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed()});
    }

    const QByteArray nts = msg.header("nts");
    if (nts == "ssdp:alive")
        msg.notifyType = SsdpMessage::NotifyType::Alive;
    else if (nts == "ssdp:byebye")
        msg.notifyType = SsdpMessage::NotifyType::ByeBye;
    else if (nts == "ssdp:update")
        msg.notifyType = SsdpMessage::NotifyType::Update;

    msg.target = QString::fromUtf8(msg.header(msg.kind == SsdpMessage::Kind::Notify ? "nt" : "st"));
    msg.usn = QString::fromUtf8(msg.header("usn"));
    msg.uuid = uuidFromUsn(msg.usn);
    msg.location = QString::fromUtf8(msg.header("location"));
    msg.server = QString::fromUtf8(msg.header("server"));
    msg.maxAge = parseMaxAge(msg.header("cache-control"));
    msg.bootId = toUInt(msg.header("bootid.upnp.org"));
    msg.nextBootId = toUInt(msg.header("nextbootid.upnp.org"));
    msg.configId = toUInt(msg.header("configid.upnp.org"));
    if (const auto id = toUInt(msg.header("deviceid.ses.com")); id && *id <= 255)
        msg.deviceId = static_cast<int>(*id);
    if (const auto port = toUInt(msg.header("searchport.upnp.org")); port && *port > 0 && *port <= 65535)
        msg.searchPort = static_cast<quint16>(*port);

    return msg;
}

QByteArray buildSearchRequest(int mx, const QByteArray &userAgent)
{
    QByteArray msg = "M-SEARCH * HTTP/1.1\r\n"
                     "HOST: 239.255.255.250:1900\r\n"
                     "MAN: \"ssdp:discover\"\r\n";
    msg += "MX: " + QByteArray::number(mx) + "\r\n";
    msg += QByteArray("ST: ") + kSatIpServerUrn + "\r\n";
    if (!userAgent.isEmpty())
        msg += "USER-AGENT: " + userAgent + "\r\n";
    msg += "\r\n";
    return msg;
}

}
