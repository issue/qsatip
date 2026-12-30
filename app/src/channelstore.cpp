// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "channelstore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>

using namespace satip;

namespace {

constexpr int FormatVersion = 1;

QString kindName(Channel::Kind k)
{
    switch (k) {
    case Channel::Kind::Tv: return QStringLiteral("tv");
    case Channel::Kind::Radio: return QStringLiteral("radio");
    case Channel::Kind::Other: break;
    }
    return QStringLiteral("other");
}

Channel::Kind kindFromName(const QString &s)
{
    if (s == u"tv")
        return Channel::Kind::Tv;
    if (s == u"radio")
        return Channel::Kind::Radio;
    return Channel::Kind::Other;
}

QString sourceName(ChannelStore::Source s)
{
    switch (s) {
    case ChannelStore::Source::Scan: return QStringLiteral("scan");
    case ChannelStore::Source::M3u: return QStringLiteral("m3u");
    case ChannelStore::Source::None: break;
    }
    return QStringLiteral("none");
}

Channel fromService(const ScanService &s)
{
    Channel c;
    c.key = QStringLiteral("dvb:%1.%2.%3").arg(s.originalNetworkId).arg(s.transportStreamId).arg(s.serviceId);
    c.name = c.originalName = s.name;
    c.kind = s.kind == ScanService::Kind::Tv ? Channel::Kind::Tv
           : s.kind == ScanService::Kind::Radio ? Channel::Kind::Radio : Channel::Kind::Other;
    c.hd = s.hd;
    c.scrambled = s.scrambled;
    c.lcn = s.lcn;
    c.service = s;
    c.serviceRef = QStringLiteral("%1.%2.%3").arg(s.originalNetworkId).arg(s.transportStreamId).arg(s.serviceId);
    return c;
}

Channel fromEntry(const M3uEntry &e)
{
    Channel c;
    c.key = QStringLiteral("url:") + e.rawUrl;
    c.name = c.originalName = e.name;
    c.lcn = e.lcn;
    c.url = e.rawUrl;
    // Radio only when the list says so; the PIDs of a query don't tell. The
    // app learns the rest from the tables while it plays.
    c.kind = e.type == M3uEntry::Type::Other ? Channel::Kind::Other
           : e.radio ? Channel::Kind::Radio : Channel::Kind::Tv;
    return c;
}

}

int ChannelStore::indexOf(const QString &key) const
{
    for (int i = 0; i < channels.size(); ++i) {
        if (channels[i].key == key)
            return i;
    }
    return -1;
}

void ChannelStore::mergeScan(const ChannelList &list)
{
    QList<Channel> incoming;
    for (const ScanService &s : list.services) {
        if (s.kind != ScanService::Kind::Data)
            incoming << fromService(s);
    }
    source = Source::Scan;
    merge(incoming);
}

void ChannelStore::mergeM3u(const QList<M3uEntry> &entries, Order order)
{
    QList<Channel> incoming;
    QStringList seen;
    for (const M3uEntry &e : entries) {
        Channel c = fromEntry(e);
        if (seen.contains(c.key))
            continue;
        seen << c.key;
        incoming << c;
    }
    source = Source::M3u;
    merge(incoming, order);
}

void ChannelStore::merge(QList<Channel> incoming, Order order)
{
    QList<Channel> result;
    QHash<QString, int> incomingIndex;
    for (int i = 0; i < incoming.size(); ++i)
        incomingIndex.insert(incoming[i].key, i);

    // Known channels in their place, with the new data and the user's changes.
    for (const Channel &old : std::as_const(channels)) {
        const auto it = incomingIndex.constFind(old.key);
        if (it == incomingIndex.constEnd())
            continue;
        Channel c = incoming[*it];
        if (old.renamed())
            c.name = old.name;
        c.hidden = old.hidden;
        if (c.serviceRef.isEmpty())
            c.serviceRef = old.serviceRef;
        c.aitPids = old.aitPids;
        // A list without radio="true" keeps what was learned while playing.
        if (!c.service && c.kind == Channel::Kind::Tv && old.kind == Channel::Kind::Radio)
            c.kind = old.kind;
        c.logo = old.logo;
        result << c;
        incoming[*it].key.clear();
    }
    for (const Channel &c : std::as_const(incoming)) {
        if (!c.key.isEmpty())
            result << c;
    }
    if (order == Order::List) {
        std::stable_sort(result.begin(), result.end(), [&incomingIndex](const Channel &a, const Channel &b) {
            return incomingIndex.value(a.key) < incomingIndex.value(b.key);
        });
    }
    channels = result;

    QSet<QString> keys;
    for (const Channel &c : std::as_const(channels))
        keys.insert(c.key);
    for (FavouriteList &f : favourites)
        f.keys.removeIf([&keys](const QString &k) { return !keys.contains(k); });
    updated = QDateTime::currentDateTimeUtc();
}

M3uEntry ChannelStore::entry(int index, const QString &host, int rtspPort) const
{
    M3uEntry e;
    if (index < 0 || index >= channels.size())
        return e;
    const Channel &c = channels[index];
    e.name = c.name;
    e.lcn = c.lcn;
    if (c.service) {
        e.type = M3uEntry::Type::Rtsp;
        e.tune = c.service->tune;
        const QString authority = rtspPort == 554 ? host : QStringLiteral("%1:%2").arg(host).arg(rtspPort);
        e.rawUrl = QStringLiteral("rtsp://%1/?%2").arg(authority, c.service->tune.toQuery());
        e.url = QUrl(e.rawUrl);
        return e;
    }
    // Parse the URL the way a list would, so placeholders get the server's host.
    const QByteArray line = "#EXTM3U\n#EXTINF:0," + c.name.toUtf8() + "\n" + c.url.toUtf8() + "\n";
    const QList<M3uEntry> parsed = parseM3u(line, QUrl(QStringLiteral("http://%1/").arg(host)));
    return parsed.isEmpty() ? e : parsed.first();
}

void ChannelStore::move(int from, int to)
{
    if (from < 0 || from >= channels.size() || to < 0 || to >= channels.size() || from == to)
        return;
    channels.move(from, to);
}

void ChannelStore::remove(int index)
{
    if (index < 0 || index >= channels.size())
        return;
    const QString key = channels[index].key;
    channels.removeAt(index);
    for (FavouriteList &f : favourites)
        f.keys.removeAll(key);
}

void ChannelStore::sortByLcn()
{
    std::stable_sort(channels.begin(), channels.end(), [](const Channel &a, const Channel &b) {
        if (a.lcn.has_value() != b.lcn.has_value())
            return a.lcn.has_value();
        if (a.lcn && *a.lcn != *b.lcn)
            return *a.lcn < *b.lcn;
        if (a.kind != b.kind)
            return int(a.kind) < int(b.kind);
        return QString::localeAwareCompare(a.originalName, b.originalName) < 0;
    });
}

void ChannelStore::sortByName()
{
    std::stable_sort(channels.begin(), channels.end(), [](const Channel &a, const Channel &b) {
        if (a.kind != b.kind)
            return int(a.kind) < int(b.kind);
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
}

QByteArray ChannelStore::toM3u(const QList<int> &indexes, const QString &host, int rtspPort) const
{
    QByteArray out = "#EXTM3U\n";
    int number = 0;
    for (int i : indexes) {
        const M3uEntry e = entry(i, host, rtspPort);
        if (e.rawUrl.isEmpty())
            continue;
        out += QStringLiteral("#EXTINF:0,%1. %2\n").arg(++number).arg(channels[i].name).toUtf8();
        out += e.rawUrl.toUtf8() + '\n';
    }
    return out;
}

QByteArray ChannelStore::toJson() const
{
    QJsonArray list;
    for (const Channel &c : channels) {
        QJsonObject o{{QStringLiteral("key"), c.key},
                      {QStringLiteral("name"), c.originalName},
                      {QStringLiteral("kind"), kindName(c.kind)}};
        if (c.renamed())
            o.insert(QStringLiteral("userName"), c.name);
        if (c.hidden)
            o.insert(QStringLiteral("hidden"), true);
        if (!c.logo.isEmpty())
            o.insert(QStringLiteral("logo"), c.logo);
        if (!c.aitPids.isEmpty()) {
            QJsonArray pids;
            for (quint16 pid : c.aitPids)
                pids << pid;
            o.insert(QStringLiteral("ait"), pids);
        }
        if (c.service) {
            o.insert(QStringLiteral("service"), c.service->toJson());
        } else {
            o.insert(QStringLiteral("url"), c.url);
            if (c.lcn)
                o.insert(QStringLiteral("lcn"), *c.lcn);
            if (!c.serviceRef.isEmpty())
                o.insert(QStringLiteral("ref"), c.serviceRef);
        }
        list << o;
    }
    QJsonArray favs;
    for (const FavouriteList &f : favourites)
        favs << QJsonObject{{QStringLiteral("name"), f.name}, {QStringLiteral("keys"), QJsonArray::fromStringList(f.keys)}};
    const QJsonObject root{{QStringLiteral("format"), FormatVersion},
                           {QStringLiteral("source"), sourceName(source)},
                           {QStringLiteral("updated"), updated.toUTC().toString(Qt::ISODate)},
                           {QStringLiteral("channels"), list},
                           {QStringLiteral("favourites"), favs}};
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

std::optional<ChannelStore> ChannelStore::fromJson(const QByteArray &json, QString *error)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    const QJsonObject root = doc.object();
    if (!doc.isObject() || root.value(QStringLiteral("format")).toInt() != FormatVersion) {
        if (error)
            *error = parseError.error != QJsonParseError::NoError ? parseError.errorString()
                                                                  : QStringLiteral("unknown format");
        return std::nullopt;
    }
    ChannelStore store;
    const QString source = root.value(QStringLiteral("source")).toString();
    store.source = source == u"scan" ? Source::Scan : source == u"m3u" ? Source::M3u : Source::None;
    store.updated = QDateTime::fromString(root.value(QStringLiteral("updated")).toString(), Qt::ISODate);
    const QJsonArray list = root.value(QStringLiteral("channels")).toArray();
    for (const QJsonValue &v : list) {
        const QJsonObject o = v.toObject();
        Channel c;
        if (o.contains(QStringLiteral("service"))) {
            const auto s = ScanService::fromJson(o.value(QStringLiteral("service")).toObject());
            if (!s)
                continue;
            c = fromService(*s);
        } else {
            c.url = o.value(QStringLiteral("url")).toString();
            if (c.url.isEmpty())
                continue;
            if (o.contains(QStringLiteral("lcn")))
                c.lcn = o.value(QStringLiteral("lcn")).toInt();
            c.serviceRef = o.value(QStringLiteral("ref")).toString();
        }
        c.key = o.value(QStringLiteral("key")).toString();
        c.originalName = o.value(QStringLiteral("name")).toString();
        c.name = o.value(QStringLiteral("userName")).toString(c.originalName);
        c.kind = kindFromName(o.value(QStringLiteral("kind")).toString());
        c.hidden = o.value(QStringLiteral("hidden")).toBool();
        c.logo = o.value(QStringLiteral("logo")).toString();
        for (const QJsonValue &pid : o.value(QStringLiteral("ait")).toArray()) {
            if (pid.toInt() > 0 && pid.toInt() < 0x1fff)
                c.aitPids << quint16(pid.toInt());
        }
        if (!c.key.isEmpty())
            store.channels << c;
    }
    const QJsonArray favs = root.value(QStringLiteral("favourites")).toArray();
    for (const QJsonValue &v : favs) {
        const QJsonObject o = v.toObject();
        FavouriteList f;
        f.name = o.value(QStringLiteral("name")).toString();
        for (const QJsonValue &k : o.value(QStringLiteral("keys")).toArray())
            f.keys << k.toString();
        store.favourites << f;
    }
    return store;
}

bool ChannelStore::save(const QString &path, QString *error) const
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(toJson()) < 0 || !file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

std::optional<ChannelStore> ChannelStore::load(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = file.errorString();
        return std::nullopt;
    }
    return fromJson(file.readAll(), error);
}

QString ChannelStore::pathFor(const QString &serverUuid)
{
    QString name = serverUuid;
    name.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]")), QStringLiteral("_"));
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/channels/") + name
        + QStringLiteral(".json");
}
