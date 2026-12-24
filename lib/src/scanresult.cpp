// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/scanner.h>

#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>

namespace satip {

namespace {

constexpr int FormatVersion = 1;

QString kindName(ScanService::Kind k)
{
    switch (k) {
    case ScanService::Kind::Tv: return QStringLiteral("tv");
    case ScanService::Kind::Radio: return QStringLiteral("radio");
    case ScanService::Kind::Data: break;
    }
    return QStringLiteral("data");
}

ScanService::Kind kindFromName(const QString &s)
{
    if (s == u"tv")
        return ScanService::Kind::Tv;
    if (s == u"radio")
        return ScanService::Kind::Radio;
    return ScanService::Kind::Data;
}

QJsonArray streamsToJson(const QList<ScanStream> &streams)
{
    QJsonArray a;
    for (const ScanStream &s : streams) {
        QJsonObject o{{QStringLiteral("pid"), s.pid}};
        if (!s.codec.isEmpty())
            o.insert(QStringLiteral("codec"), s.codec);
        if (!s.language.isEmpty())
            o.insert(QStringLiteral("lang"), s.language);
        if (s.audioDescription)
            o.insert(QStringLiteral("ad"), true);
        a << o;
    }
    return a;
}

QList<ScanStream> streamsFromJson(const QJsonValue &v)
{
    QList<ScanStream> list;
    const QJsonArray a = v.toArray();
    for (const QJsonValue &e : a) {
        const QJsonObject o = e.toObject();
        ScanStream s;
        s.pid = quint16(o.value(QStringLiteral("pid")).toInt());
        s.codec = o.value(QStringLiteral("codec")).toString();
        s.language = o.value(QStringLiteral("lang")).toString();
        s.audioDescription = o.value(QStringLiteral("ad")).toBool();
        if (s.pid)
            list << s;
    }
    return list;
}

std::optional<TuneRequest> tuneFromJson(const QJsonValue &v)
{
    if (!v.isString())
        return std::nullopt;
    return TuneRequest::fromQuery(v.toString());
}

}

QList<quint16> ScanService::pids() const
{
    QList<quint16> list{0};
    auto add = [&list](quint16 pid) {
        if (pid && pid < 0x1fff && !list.contains(pid))
            list << pid;
    };
    add(pmtPid);
    add(pcrPid);
    add(videoPid);
    for (const QList<ScanStream> *streams : {&audio, &subtitles, &teletext}) {
        for (const ScanStream &s : *streams)
            add(s.pid);
    }
    std::sort(list.begin(), list.end());
    return list;
}

QJsonObject ScanService::toJson() const
{
    QJsonObject o{
        {QStringLiteral("onid"), originalNetworkId},
        {QStringLiteral("tsid"), transportStreamId},
        {QStringLiteral("sid"), serviceId},
        {QStringLiteral("name"), name},
        {QStringLiteral("kind"), kindName(kind)},
        {QStringLiteral("serviceType"), serviceType},
        {QStringLiteral("pmt"), pmtPid},
        {QStringLiteral("tune"), tune.toQuery()},
    };
    if (!provider.isEmpty())
        o.insert(QStringLiteral("provider"), provider);
    if (!networkName.isEmpty())
        o.insert(QStringLiteral("network"), networkName);
    if (hd)
        o.insert(QStringLiteral("hd"), true);
    if (scrambled)
        o.insert(QStringLiteral("scrambled"), true);
    if (lcn)
        o.insert(QStringLiteral("lcn"), *lcn);
    if (pcrPid != 0x1fff)
        o.insert(QStringLiteral("pcr"), pcrPid);
    if (videoPid) {
        o.insert(QStringLiteral("video"), QJsonObject{{QStringLiteral("pid"), videoPid},
                                                      {QStringLiteral("codec"), videoCodec}});
    }
    if (!audio.isEmpty())
        o.insert(QStringLiteral("audio"), streamsToJson(audio));
    if (!subtitles.isEmpty())
        o.insert(QStringLiteral("subtitles"), streamsToJson(subtitles));
    if (!teletext.isEmpty())
        o.insert(QStringLiteral("teletext"), streamsToJson(teletext));
    return o;
}

std::optional<ScanService> ScanService::fromJson(const QJsonObject &o)
{
    const auto tune = tuneFromJson(o.value(QStringLiteral("tune")));
    if (!tune)
        return std::nullopt;
    ScanService s;
    s.tune = *tune;
    s.originalNetworkId = quint16(o.value(QStringLiteral("onid")).toInt());
    s.transportStreamId = quint16(o.value(QStringLiteral("tsid")).toInt());
    s.serviceId = quint16(o.value(QStringLiteral("sid")).toInt());
    s.name = o.value(QStringLiteral("name")).toString();
    s.provider = o.value(QStringLiteral("provider")).toString();
    s.networkName = o.value(QStringLiteral("network")).toString();
    s.kind = kindFromName(o.value(QStringLiteral("kind")).toString());
    s.serviceType = quint8(o.value(QStringLiteral("serviceType")).toInt());
    s.hd = o.value(QStringLiteral("hd")).toBool();
    s.scrambled = o.value(QStringLiteral("scrambled")).toBool();
    if (o.contains(QStringLiteral("lcn")))
        s.lcn = o.value(QStringLiteral("lcn")).toInt();
    s.pmtPid = quint16(o.value(QStringLiteral("pmt")).toInt());
    s.pcrPid = quint16(o.value(QStringLiteral("pcr")).toInt(0x1fff));
    const QJsonObject video = o.value(QStringLiteral("video")).toObject();
    s.videoPid = quint16(video.value(QStringLiteral("pid")).toInt());
    s.videoCodec = video.value(QStringLiteral("codec")).toString();
    s.audio = streamsFromJson(o.value(QStringLiteral("audio")));
    s.subtitles = streamsFromJson(o.value(QStringLiteral("subtitles")));
    s.teletext = streamsFromJson(o.value(QStringLiteral("teletext")));
    return s;
}

QJsonObject ScanTransponder::toJson() const
{
    QJsonObject o{
        {QStringLiteral("tune"), tune.toQuery()},
        {QStringLiteral("onid"), originalNetworkId},
        {QStringLiteral("tsid"), transportStreamId},
        {QStringLiteral("services"), services},
        {QStringLiteral("level"), level},
        {QStringLiteral("quality"), quality},
    };
    if (networkId)
        o.insert(QStringLiteral("networkId"), networkId);
    if (!networkName.isEmpty())
        o.insert(QStringLiteral("network"), networkName);
    if (orbitalPosition)
        o.insert(QStringLiteral("position"), *orbitalPosition);
    return o;
}

std::optional<ScanTransponder> ScanTransponder::fromJson(const QJsonObject &o)
{
    const auto tune = tuneFromJson(o.value(QStringLiteral("tune")));
    if (!tune)
        return std::nullopt;
    ScanTransponder t;
    t.tune = *tune;
    t.originalNetworkId = quint16(o.value(QStringLiteral("onid")).toInt());
    t.transportStreamId = quint16(o.value(QStringLiteral("tsid")).toInt());
    t.networkId = quint16(o.value(QStringLiteral("networkId")).toInt());
    t.networkName = o.value(QStringLiteral("network")).toString();
    t.services = o.value(QStringLiteral("services")).toInt();
    t.level = o.value(QStringLiteral("level")).toInt();
    t.quality = o.value(QStringLiteral("quality")).toInt();
    if (o.contains(QStringLiteral("position")))
        t.orbitalPosition = o.value(QStringLiteral("position")).toInt();
    return t;
}

void ChannelList::sort()
{
    std::stable_sort(services.begin(), services.end(), [](const ScanService &a, const ScanService &b) {
        if (a.lcn.has_value() != b.lcn.has_value())
            return a.lcn.has_value();
        if (a.lcn && *a.lcn != *b.lcn)
            return *a.lcn < *b.lcn;
        // TV before radio before data, then by name.
        if (a.kind != b.kind)
            return int(a.kind) < int(b.kind);
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
}

QByteArray ChannelList::toJson() const
{
    QJsonArray tps;
    for (const ScanTransponder &t : transponders)
        tps << t.toJson();
    QJsonArray svcs;
    for (const ScanService &s : services)
        svcs << s.toJson();
    const QJsonObject root{
        {QStringLiteral("format"), FormatVersion},
        {QStringLiteral("created"), created.toUTC().toString(Qt::ISODate)},
        {QStringLiteral("server"), server},
        {QStringLiteral("transponders"), tps},
        {QStringLiteral("services"), svcs},
    };
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

std::optional<ChannelList> ChannelList::fromJson(const QByteArray &json, QString *error)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (!doc.isObject()) {
        if (error)
            *error = parseError.error != QJsonParseError::NoError ? parseError.errorString()
                                                                  : QStringLiteral("not a channel list");
        return std::nullopt;
    }
    const QJsonObject root = doc.object();
    const int format = root.value(QStringLiteral("format")).toInt();
    if (format < 1 || format > FormatVersion) {
        if (error)
            *error = QStringLiteral("unknown channel list format %1").arg(format);
        return std::nullopt;
    }
    ChannelList list;
    list.created = QDateTime::fromString(root.value(QStringLiteral("created")).toString(), Qt::ISODate);
    list.server = root.value(QStringLiteral("server")).toString();
    const QJsonArray tps = root.value(QStringLiteral("transponders")).toArray();
    for (const QJsonValue &v : tps) {
        if (auto t = ScanTransponder::fromJson(v.toObject()))
            list.transponders << *t;
    }
    const QJsonArray svcs = root.value(QStringLiteral("services")).toArray();
    for (const QJsonValue &v : svcs) {
        if (auto s = ScanService::fromJson(v.toObject()))
            list.services << *s;
    }
    return list;
}

QByteArray ChannelList::toM3u(const QString &host, int rtspPort, bool includeScrambled) const
{
    QByteArray out = "#EXTM3U\n";
    const QString authority = rtspPort == 554 ? host : QStringLiteral("%1:%2").arg(host).arg(rtspPort);
    int number = 0;
    for (const ScanService &s : services) {
        if (s.scrambled && !includeScrambled)
            continue;
        if (s.kind == ScanService::Kind::Data)
            continue;
        number = s.lcn ? *s.lcn : number + 1;
        const char *radio = s.kind == ScanService::Kind::Radio ? " radio=\"true\"" : "";
        out += QStringLiteral("#EXTINF:0%1,%2. %3\n").arg(QLatin1String(radio)).arg(number).arg(s.name).toUtf8();
        out += QStringLiteral("rtsp://%1/?%2\n").arg(authority, s.tune.toQuery()).toUtf8();
    }
    return out;
}

}
