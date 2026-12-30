// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/m3u.h>
#include <satip/scanner.h>

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

// A channel as the user sees it: from a scan or from the server's M3U list,
// with the user's name and visibility.
struct Channel
{
    enum class Kind { Tv, Radio, Other };

    QString key;          // "dvb:onid.tsid.sid" or "url:<url as written>"
    QString name;         // shown
    QString originalName; // from the scan or the list
    bool hidden = false;
    Kind kind = Kind::Tv;
    bool hd = false;
    bool scrambled = false;
    std::optional<int> lcn;

    std::optional<satip::ScanService> service; // from a scan
    QString url;                               // from an M3U list
    // "onid.tsid.sid" for the programme guide: from the scan, or learned
    // from the tables while an M3U channel plays.
    QString serviceRef;
    // PIDs of the HbbTV table, learned from the PMT while it plays.
    QList<quint16> aitPids;
    // Chosen by hand: a path in the logo collection, or "none". Empty: automatic.
    QString logo;

    bool renamed() const { return name != originalName; }
};

struct FavouriteList
{
    QString name;
    QStringList keys;
};

// The channels of one server in the user's order, saved as JSON.
class ChannelStore
{
public:
    enum class Source { None, Scan, M3u };
    enum class Order { Keep, List };

    QList<Channel> channels;
    QList<FavouriteList> favourites;
    Source source = Source::None;
    QDateTime updated;

    bool isEmpty() const { return channels.isEmpty(); }
    int indexOf(const QString &key) const;

    // Takes the channels of a scan or a list. Channels already known keep
    // their place, name and visibility; new ones go to the end; channels that
    // are gone are dropped (also from the favourites). Order::List
    // sorts them like the list.
    void mergeScan(const satip::ChannelList &list);
    void mergeM3u(const QList<satip::M3uEntry> &entries, Order order = Order::Keep);

    // The playable entry, with host and port of the server for scanned channels.
    satip::M3uEntry entry(int index, const QString &host, int rtspPort = 554) const;

    void move(int from, int to);
    void remove(int index);
    // Back to the order of the scan (by LCN) or the list.
    void sortByLcn();
    void sortByName();

    // Extended M3U of the given channels, numbered in that order.
    QByteArray toM3u(const QList<int> &indexes, const QString &host, int rtspPort = 554) const;

    QByteArray toJson() const;
    static std::optional<ChannelStore> fromJson(const QByteArray &json, QString *error = nullptr);

    bool save(const QString &path, QString *error = nullptr) const;
    static std::optional<ChannelStore> load(const QString &path, QString *error = nullptr);

    // Where the list of a server is kept.
    static QString pathFor(const QString &serverUuid);

private:
    void merge(QList<Channel> incoming, Order order = Order::Keep);
};
