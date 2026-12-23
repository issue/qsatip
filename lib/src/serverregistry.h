// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/discovery.h>
#include <satip/ssdp.h>

#include <QHash>

namespace satip {

// The rules of discovery without any I/O: feed it messages and fetch results
// with the current time, act on the events it returns.
class ServerRegistry
{
public:
    struct Event
    {
        enum class Type { Added, Changed, Removed, Fetch };
        Type type;
        QString uuid;
        QUrl url; // for Fetch
    };

    // localAddress/prefixLength describe the interface the message came in on;
    // a location in that subnet is preferred.
    QList<Event> handleMessage(const SsdpMessage &msg, const QHostAddress &localAddress, int prefixLength,
                               const QDateTime &now);
    QList<Event> descriptionFetched(const QString &uuid, const QUrl &url, const ServerDescription &description,
                                    const QDateTime &now);
    QList<Event> descriptionFailed(const QString &uuid, const QUrl &url);
    QList<Event> expire(const QDateTime &now);

    // A manual server is known by its description; returns the uuid used.
    QString addManual(const QUrl &url, const ServerDescription &description, const QDateTime &now,
                      QList<Event> *events);
    QList<Event> removeManual(const QString &uuid);

    QList<ServerInfo> servers() const;
    const ServerInfo *find(const QString &uuid) const;

    static constexpr int DefaultMaxAge = 1800;

private:
    struct Location
    {
        QDateTime expires;
        bool sameSubnet = false;
        QDateTime lastSeen;
    };

    struct Entry
    {
        ServerInfo info;
        QHash<QUrl, Location> locations;
        bool announced = false;   // Added was sent
        bool described = false;   // a description was fetched at least once
        bool fetchNeeded = false; // the description is out of date
        bool fetching = false;
        bool refetch = false; // fetch again once the running one finishes
    };

    void updateLocations(Entry &e);
    QList<Event> requestFetch(Entry &e);

    QHash<QString, Entry> m_entries;
};

}
