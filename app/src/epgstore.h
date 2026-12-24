// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/si.h>

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QSqlDatabase>
#include <QTimer>

#include <optional>

struct EpgEvent
{
    QString service; // "onid.tsid.sid"
    int eventId = 0;
    QDateTime start; // UTC
    int duration = 0; // seconds
    QString title;
    QString shortText;
    QString longText;
    QString language;
    int genre = -1;  // content nibble level 1 (0x1 film ... 0xB), -1 when unknown
    int minimumAge = 0;

    QDateTime end() const { return start.addSecs(duration); }
    bool isValid() const { return start.isValid(); }
};

// Programme data from the EIT, kept in SQLite in the app data folder.
class EpgStore : public QObject
{
    Q_OBJECT
public:
    explicit EpgStore(QObject *parent = nullptr);
    ~EpgStore() override;

    // An empty path uses the app data folder; ":memory:" keeps nothing.
    bool open(const QString &path = {});

    static QString serviceRef(quint16 onid, quint16 tsid, quint16 sid);

    void add(const satip::si::Eit &eit);
    void add(const QString &service, const QList<satip::si::Event> &events);

    struct NowNext
    {
        EpgEvent now;
        EpgEvent next;
    };
    // Cached; refreshed when events come in and every minute.
    NowNext nowNext(const QString &service) const;
    NowNext nowNextAt(const QString &service, const QDateTime &time) const;
    QList<EpgEvent> events(const QString &service, const QDateTime &from, const QDateTime &to) const;
    // Title or text containing the words, from now on.
    QList<EpgEvent> search(const QString &text, int limit = 200) const;
    // Removes what ended before the given time.
    void prune(const QDateTime &before);

    static QString genreName(int genre);

signals:
    // Some services got new events; emitted at most a few times a second.
    void changed();

private:
    void pruneOld();
    EpgEvent eventFromQuery(const class QSqlQuery &q) const;
    QSqlDatabase db() const;

    QString m_connection;
    mutable QHash<QString, NowNext> m_cache;
    QTimer m_changedTimer;
    QTimer m_minuteTimer;
    QTimer m_pruneTimer;
};
