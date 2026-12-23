// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDateTime>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>

#include <optional>

struct Channel;
namespace satip {
struct TuneRequest;
}
class QNetworkAccessManager;
class QNetworkReply;

// The file list of the tv-logos collection and the matching of channel names
// against it. No network here.
class LogoIndex
{
public:
    struct Hints
    {
        // Country codes as the collection writes them ("de", "uk"), with weights.
        QHash<QString, int> countries;
        // Where the channels are watched: where most of the list is from,
        // else the device's country.
        QString localCountry;
    };
    struct Candidate
    {
        QString path;
        QString country;
        int score = 0;
    };

    // Paths as in the repository, "countries/germany/zdf-de.png". Only the
    // country folders are taken.
    void setPaths(const QStringList &paths);
    bool isEmpty() const { return m_byKey.isEmpty(); }
    int size() const { return int(m_paths.size()); }

    // The best logo for a channel name, or nothing when it is unclear.
    std::optional<QString> match(const QString &name, const Hints &hints) const;
    // All files for the name, best first, also weak ones; for choosing by hand.
    QList<Candidate> candidates(const QString &name, const Hints &hints) const;
    // The country most of the names clearly belong to, from names whose
    // logos are all of one country; empty when that is not clear.
    QString dominantCountry(const QStringList &names) const;
    // Files whose name contains the text.
    QStringList search(const QString &text, int limit = 60) const;
    // The countries with logos, by code ("de"), with the folder they are in
    // ("germany"). Regions left out.
    QMap<QString, QString> countries() const;

    // Lower case, no accents, no "HD", no separators: "ProSieben HD" -> "prosieben".
    static QString compact(const QString &name);
    // Language codes in brackets at the end of a name, "TVR (rum)".
    static QString bracketLanguage(const QString &name);
    // Countries where a language (ISO 639-2) is spoken, as collection codes.
    static QStringList countriesOfLanguage(const QString &language);
    // The country of a terrestrial original_network_id (0x2000 + ISO 3166 number).
    static QString countryOfNetwork(quint16 onid);
    // "DEU" -> "de", as ISO 3166 alpha-3 stands in the time offset table.
    static QString countryOfIso3(const QString &code);
    static Hints hintsFor(const Channel &channel, const QString &localCountry, const QString &listCountry = {});

private:
    struct Entry
    {
        QString path;
        QString country;
        bool alt = false; // a second version of a logo
        bool hd = false;  // from an "hd" folder or named so
    };
    QList<Candidate> rank(const QList<Entry> &entries, const Hints &hints) const;

    QStringList m_paths;
    QHash<QString, QList<Entry>> m_byKey;
};

// Loads channel logos from the tv-logos collection on GitHub when switched on,
// and keeps them on disk.
class LogoProvider : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    Q_PROPERTY(int logoCount READ logoCount NOTIFY readyChanged)
    Q_PROPERTY(QString status READ status NOTIFY readyChanged)
    // Chosen by hand, "de"; empty for automatic.
    Q_PROPERTY(QString country READ country WRITE setCountry NOTIFY countryChanged)
    // What automatic stands for now.
    Q_PROPERTY(QString automaticCountry READ automaticCountry NOTIFY countryChanged)

public:
    explicit LogoProvider(QObject *parent = nullptr);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    bool ready() const { return !m_index.isEmpty(); }
    int logoCount() const { return m_index.size(); }
    QString status() const { return m_status; }

    // A file URL when the logo is on disk; otherwise empty, and it is fetched
    // and logosChanged() follows.
    QString logoFor(const Channel &channel);
    // {path, url, country} for choosing by hand; url is the remote one.
    QVariantList candidatesFor(const Channel &channel) const;
    Q_INVOKABLE QVariantList search(const QString &text) const;
    // The original names of all channels, for the country of the list.
    void setChannelNames(const QStringList &names);
    QString country() const { return m_country; }
    void setCountry(const QString &country);
    QString automaticCountry() const;
    // {code, name} for each country with logos, by name.
    Q_INVOKABLE QVariantList countries() const;
    static QString countryName(const QString &code);
    // The server whose channels are shown.
    void setServer(const QString &uuid);
    // The country the time offset table of a tuned transponder names: it
    // counts for every channel of that server and satellite, saved across
    // starts. Ahead of the list's country.
    void setBroadcastCountry(const QString &server, const satip::TuneRequest &tune, const QString &iso3);
    // The satellite a request is for, 0 for cable and terrestrial.
    static int sourceOf(const satip::TuneRequest &tune);
    // Drops downloaded logos and the file list.
    Q_INVOKABLE void clearCache();

    static QString remoteUrl(const QString &path);
    static constexpr int IndexMaxAgeDays = 7;

signals:
    void enabledChanged();
    void readyChanged();
    void logosChanged();
    void countryChanged();

private:
    QString cacheDir() const;
    QString resolve(const Channel &channel) const;
    void loadIndex();
    void fetchIndex();
    void download(const QString &path);
    void pump();
    void updateListCountry();
    QString areaCountry(const Channel &channel) const;

    bool m_enabled = false;
    LogoIndex m_index;
    QDateTime m_indexTime;
    QString m_localCountry;
    QStringList m_channelNames;
    QString m_listCountry;
    QString m_server;
    QString m_country;
    QHash<QString, QString> m_broadcastCountries; // "server/source" -> collection code
    QString m_status;
    QNetworkAccessManager *m_nam = nullptr;
    bool m_fetchingIndex = false;
    QStringList m_queue;
    QSet<QString> m_pending;
    QSet<QString> m_failed;
    int m_running = 0;
    mutable QHash<QString, QString> m_resolved; // channel description -> path, "" for none
    QTimer m_changedTimer;
};
