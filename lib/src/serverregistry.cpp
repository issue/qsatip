// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "serverregistry.h"

#include <algorithm>

namespace satip {

namespace {

using Event = ServerRegistry::Event;

Event event(Event::Type type, const QString &uuid, const QUrl &url = {})
{
    return Event{type, uuid, url};
}

}

void ServerRegistry::updateLocations(Entry &e)
{
    QList<QUrl> urls = e.locations.keys();
    std::sort(urls.begin(), urls.end(), [&e](const QUrl &a, const QUrl &b) {
        const Location &la = e.locations[a];
        const Location &lb = e.locations[b];
        if (la.sameSubnet != lb.sameSubnet)
            return la.sameSubnet;
        if (la.lastSeen != lb.lastSeen)
            return la.lastSeen > lb.lastSeen;
        return a.toString() < b.toString();
    });
    e.info.locations = urls;
    e.info.location = urls.value(0);

    QDateTime expires;
    if (!e.info.manual) {
        for (const Location &l : std::as_const(e.locations)) {
            if (l.expires.isValid() && (!expires.isValid() || l.expires > expires))
                expires = l.expires;
        }
    }
    e.info.expires = expires;
}

QList<Event> ServerRegistry::requestFetch(Entry &e)
{
    e.fetchNeeded = true;
    if (e.fetching) {
        e.refetch = true;
        return {};
    }
    if (e.info.location.isEmpty())
        return {};
    e.fetching = true;
    return {event(Event::Type::Fetch, e.info.uuid, e.info.location)};
}

QList<Event> ServerRegistry::handleMessage(const SsdpMessage &msg, const QHostAddress &localAddress,
                                           int prefixLength, const QDateTime &now)
{
    if (msg.kind == SsdpMessage::Kind::SearchRequest || !msg.isSatIpServer() || msg.uuid.isEmpty())
        return {};

    auto it = m_entries.find(msg.uuid);

    if (msg.notifyType == SsdpMessage::NotifyType::ByeBye) {
        if (it == m_entries.end())
            return {};
        if (it->info.manual) {
            // Keep the manual location, drop what SSDP told us.
            for (auto loc = it->locations.begin(); loc != it->locations.end();) {
                loc = loc->expires.isValid() ? it->locations.erase(loc) : std::next(loc);
            }
            updateLocations(*it);
            return {};
        }
        const bool announced = it->announced;
        m_entries.erase(it);
        return announced ? QList<Event>{event(Event::Type::Removed, msg.uuid)} : QList<Event>{};
    }

    const QUrl url(msg.location);
    if (!url.isValid() || url.host().isEmpty())
        return {};

    if (it == m_entries.end()) {
        it = m_entries.insert(msg.uuid, Entry{});
        it->info.uuid = msg.uuid;
    }
    Entry &e = *it;

    const QUrl oldPreferred = e.info.location;
    const QList<QUrl> oldLocations = e.info.locations;

    Location loc;
    loc.expires = now.addSecs(msg.maxAge > 0 ? msg.maxAge : DefaultMaxAge);
    loc.lastSeen = now;
    const QHostAddress host(url.host());
    loc.sameSubnet = !localAddress.isNull() && !host.isNull() && host.isInSubnet(localAddress, prefixLength);
    if (const auto old = e.locations.constFind(url); old != e.locations.cend()) {
        loc.sameSubnet = loc.sameSubnet || old->sameSubnet;
        if (!old->expires.isValid())
            loc.expires = {}; // entered by hand, never expires
    }
    e.locations.insert(url, loc);
    updateLocations(e);

    e.info.lastSeen = now;
    if (!msg.server.isEmpty())
        e.info.serverHeader = msg.server;
    if (msg.deviceId)
        e.info.deviceId = msg.deviceId;

    // A change found now must be fetched even if a fetch is running; a
    // description that is merely missing is fetched once.
    bool changed = false;

    if (msg.notifyType == SsdpMessage::NotifyType::Update) {
        // The server announces the BOOTID it will use from now on.
        if (msg.nextBootId)
            e.info.bootId = msg.nextBootId;
    } else if (msg.bootId) {
        if (e.info.bootId && *e.info.bootId != *msg.bootId)
            changed = true; // the server restarted
        e.info.bootId = msg.bootId;
    }
    if (msg.configId) {
        if (e.info.configId && *e.info.configId != *msg.configId)
            changed = true;
        e.info.configId = msg.configId;
    }
    if (e.described && e.info.location != oldPreferred)
        changed = true; // relative URLs in the description follow the address

    if (changed || ((!e.described || e.fetchNeeded) && !e.fetching))
        return requestFetch(e);
    if (e.announced && e.info.locations != oldLocations)
        return {event(Event::Type::Changed, e.info.uuid)};
    return {};
}

QList<Event> ServerRegistry::descriptionFetched(const QString &uuid, const QUrl &url,
                                                const ServerDescription &description, const QDateTime &now)
{
    Q_UNUSED(url)
    auto it = m_entries.find(uuid);
    if (it == m_entries.end())
        return {};
    Entry &e = *it;
    e.fetching = false;
    e.fetchNeeded = false;
    e.described = true;
    e.info.description = description;
    e.info.lastSeen = now;

    QList<Event> events;
    events.append(event(e.announced ? Event::Type::Changed : Event::Type::Added, uuid));
    e.announced = true;
    if (e.refetch) {
        e.refetch = false;
        events.append(requestFetch(e));
    }
    return events;
}

QList<Event> ServerRegistry::descriptionFailed(const QString &uuid, const QUrl &url)
{
    Q_UNUSED(url)
    auto it = m_entries.find(uuid);
    if (it == m_entries.end())
        return {};
    it->fetching = false;
    // fetchNeeded stays set, so the next announcement tries again.
    if (it->refetch) {
        it->refetch = false;
        return requestFetch(*it);
    }
    return {};
}

QList<Event> ServerRegistry::expire(const QDateTime &now)
{
    QList<Event> events;
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        Entry &e = *it;
        const QUrl oldPreferred = e.info.location;
        bool changed = false;
        for (auto loc = e.locations.begin(); loc != e.locations.end();) {
            if (loc->expires.isValid() && loc->expires <= now) {
                loc = e.locations.erase(loc);
                changed = true;
            } else {
                ++loc;
            }
        }
        if (e.locations.isEmpty()) {
            if (e.announced)
                events.append(event(Event::Type::Removed, e.info.uuid));
            it = m_entries.erase(it);
            continue;
        }
        if (changed) {
            updateLocations(e);
            if (e.described && e.info.location != oldPreferred)
                events.append(requestFetch(e));
            else if (e.announced)
                events.append(event(Event::Type::Changed, e.info.uuid));
        }
        ++it;
    }
    return events;
}

QString ServerRegistry::addManual(const QUrl &url, const ServerDescription &description, const QDateTime &now,
                                  QList<Event> *events)
{
    QString uuid = description.uuid;
    if (uuid.isEmpty())
        uuid = QStringLiteral("manual:%1:%2").arg(url.host()).arg(url.port(80));

    auto it = m_entries.find(uuid);
    if (it == m_entries.end()) {
        it = m_entries.insert(uuid, Entry{});
        it->info.uuid = uuid;
    }
    Entry &e = *it;
    e.info.manual = true;
    Location loc;
    loc.sameSubnet = true;
    loc.lastSeen = now;
    e.locations.insert(url, loc);
    updateLocations(e);
    e.info.description = description;
    e.info.lastSeen = now;
    e.described = true;
    e.fetchNeeded = false;

    if (events)
        events->append(event(e.announced ? Event::Type::Changed : Event::Type::Added, uuid));
    e.announced = true;
    return uuid;
}

QList<Event> ServerRegistry::removeManual(const QString &uuid)
{
    auto it = m_entries.find(uuid);
    if (it == m_entries.end() || !it->info.manual)
        return {};
    for (auto loc = it->locations.begin(); loc != it->locations.end();)
        loc = loc->expires.isValid() ? std::next(loc) : it->locations.erase(loc);
    if (it->locations.isEmpty()) {
        m_entries.erase(it);
        return {event(Event::Type::Removed, uuid)};
    }
    it->info.manual = false;
    updateLocations(*it);
    return {event(Event::Type::Changed, uuid)};
}

QList<ServerInfo> ServerRegistry::servers() const
{
    QList<ServerInfo> list;
    for (const Entry &e : m_entries) {
        if (e.announced)
            list.append(e.info);
    }
    std::sort(list.begin(), list.end(), [](const ServerInfo &a, const ServerInfo &b) {
        return a.displayName().localeAwareCompare(b.displayName()) < 0;
    });
    return list;
}

const ServerInfo *ServerRegistry::find(const QString &uuid) const
{
    const auto it = m_entries.constFind(uuid);
    return it != m_entries.cend() && it->announced ? &it->info : nullptr;
}

}
