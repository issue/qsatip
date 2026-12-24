// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "epgstore.h"

#include <QDir>
#include <QLoggingCategory>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

Q_LOGGING_CATEGORY(lcEpg, "qsatip.epg", QtInfoMsg)

using namespace satip;

EpgStore::EpgStore(QObject *parent) : QObject(parent), m_connection(QUuid::createUuid().toString())
{
    m_changedTimer.setSingleShot(true);
    m_changedTimer.setInterval(300);
    connect(&m_changedTimer, &QTimer::timeout, this, [this] {
        m_cache.clear();
        emit changed();
    });
    // Now and next move on with the clock.
    m_minuteTimer.setInterval(60 * 1000);
    connect(&m_minuteTimer, &QTimer::timeout, this, [this] {
        m_cache.clear();
        emit changed();
    });
    m_minuteTimer.start();
    // The app may run for weeks.
    m_pruneTimer.setInterval(60 * 60 * 1000);
    connect(&m_pruneTimer, &QTimer::timeout, this, &EpgStore::pruneOld);
}

EpgStore::~EpgStore()
{
    {
        QSqlDatabase d = db();
        if (d.isOpen())
            d.close();
    }
    QSqlDatabase::removeDatabase(m_connection);
}

QSqlDatabase EpgStore::db() const
{
    return QSqlDatabase::database(m_connection, false);
}

bool EpgStore::open(const QString &path)
{
    QString file = path;
    if (file.isEmpty()) {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir().mkpath(dir);
        file = dir + QStringLiteral("/epg.sqlite");
    }
    QSqlDatabase d = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    d.setDatabaseName(file);
    if (!d.open()) {
        qCWarning(lcEpg) << "cannot open" << file << d.lastError().text();
        return false;
    }
    QSqlQuery q(d);
    q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    q.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
    const bool ok = q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS events ("
                                          " service TEXT NOT NULL, event_id INTEGER NOT NULL,"
                                          " start INTEGER NOT NULL, duration INTEGER NOT NULL,"
                                          " title TEXT, short_text TEXT, long_text TEXT, language TEXT,"
                                          " genre INTEGER, min_age INTEGER,"
                                          " PRIMARY KEY (service, event_id))"))
        && q.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS events_by_time ON events (service, start)"));
    if (!ok) {
        qCWarning(lcEpg) << "cannot set up the database:" << q.lastError().text();
        return false;
    }
    pruneOld();
    m_pruneTimer.start();
    return true;
}

QString EpgStore::serviceRef(quint16 onid, quint16 tsid, quint16 sid)
{
    return QStringLiteral("%1.%2.%3").arg(onid).arg(tsid).arg(sid);
}

void EpgStore::add(const si::Eit &eit)
{
    add(serviceRef(eit.originalNetworkId, eit.transportStreamId, eit.serviceId), eit.events);
}

void EpgStore::add(const QString &service, const QList<si::Event> &events)
{
    QSqlDatabase d = db();
    if (!d.isOpen() || events.isEmpty())
        return;
    d.transaction();
    QSqlQuery drop(d);
    // A programme that moved or was replaced: what overlaps under another id goes.
    drop.prepare(QStringLiteral("DELETE FROM events WHERE service = ? AND event_id <> ? AND start < ? AND start + duration > ?"));
    QSqlQuery insert(d);
    insert.prepare(QStringLiteral("INSERT OR REPLACE INTO events VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    for (const si::Event &e : events) {
        if (!e.start.isValid() || e.durationSeconds <= 0 || e.name.isEmpty())
            continue;
        const qint64 start = e.start.toSecsSinceEpoch();
        drop.addBindValue(service);
        drop.addBindValue(e.eventId);
        drop.addBindValue(start + e.durationSeconds);
        drop.addBindValue(start);
        drop.exec();
        insert.addBindValue(service);
        insert.addBindValue(e.eventId);
        insert.addBindValue(start);
        insert.addBindValue(e.durationSeconds);
        insert.addBindValue(e.name);
        insert.addBindValue(e.shortText);
        insert.addBindValue(e.extendedText);
        insert.addBindValue(e.language);
        insert.addBindValue(e.contentNibbles.isEmpty() ? -1 : int(e.contentNibbles.first() >> 4));
        insert.addBindValue(e.minimumAge);
        if (!insert.exec())
            qCWarning(lcEpg) << "insert failed:" << insert.lastError().text();
    }
    d.commit();
    if (!m_changedTimer.isActive())
        m_changedTimer.start();
}

EpgEvent EpgStore::eventFromQuery(const QSqlQuery &q) const
{
    EpgEvent e;
    e.service = q.value(0).toString();
    e.eventId = q.value(1).toInt();
    e.start = QDateTime::fromSecsSinceEpoch(q.value(2).toLongLong(), QTimeZone::UTC);
    e.duration = q.value(3).toInt();
    e.title = q.value(4).toString();
    e.shortText = q.value(5).toString();
    e.longText = q.value(6).toString();
    e.language = q.value(7).toString();
    e.genre = q.value(8).toInt();
    e.minimumAge = q.value(9).toInt();
    return e;
}

EpgStore::NowNext EpgStore::nowNext(const QString &service) const
{
    if (service.isEmpty())
        return {};
    const auto it = m_cache.constFind(service);
    if (it != m_cache.constEnd())
        return *it;
    const NowNext result = nowNextAt(service, QDateTime::currentDateTimeUtc());
    m_cache.insert(service, result);
    return result;
}

EpgStore::NowNext EpgStore::nowNextAt(const QString &service, const QDateTime &time) const
{
    NowNext result;
    QSqlDatabase d = db();
    if (!d.isOpen() || service.isEmpty())
        return result;
    const qint64 now = time.toSecsSinceEpoch();
    QSqlQuery q(d);
    q.prepare(QStringLiteral("SELECT * FROM events WHERE service = ? AND start + duration > ? ORDER BY start LIMIT 2"));
    q.addBindValue(service);
    q.addBindValue(now);
    if (!q.exec())
        return result;
    QList<EpgEvent> found;
    while (q.next())
        found << eventFromQuery(q);
    if (!found.isEmpty() && found.first().start.toSecsSinceEpoch() <= now) {
        result.now = found.first();
        if (found.size() > 1)
            result.next = found.at(1);
    } else if (!found.isEmpty()) {
        result.next = found.first(); // a gap: nothing running now
    }
    return result;
}

QList<EpgEvent> EpgStore::events(const QString &service, const QDateTime &from, const QDateTime &to) const
{
    QList<EpgEvent> list;
    QSqlDatabase d = db();
    if (!d.isOpen())
        return list;
    QSqlQuery q(d);
    q.prepare(QStringLiteral("SELECT * FROM events WHERE service = ? AND start < ? AND start + duration > ? ORDER BY start"));
    q.addBindValue(service);
    q.addBindValue(to.toSecsSinceEpoch());
    q.addBindValue(from.toSecsSinceEpoch());
    if (q.exec()) {
        while (q.next())
            list << eventFromQuery(q);
    }
    return list;
}

QList<EpgEvent> EpgStore::search(const QString &text, int limit) const
{
    QList<EpgEvent> list;
    QSqlDatabase d = db();
    const QString needle = text.trimmed();
    if (!d.isOpen() || needle.isEmpty())
        return list;
    // LIKE folds ASCII case only; that covers most searches.
    QString pattern = needle;
    pattern.replace(u'\\', QStringLiteral("\\\\")).replace(u'%', QStringLiteral("\\%")).replace(u'_', QStringLiteral("\\_"));
    pattern = u'%' + pattern + u'%';
    QSqlQuery q(d);
    q.prepare(QStringLiteral("SELECT * FROM events WHERE start + duration > ? AND (title LIKE ? ESCAPE '\\' OR short_text LIKE ? ESCAPE '\\'"
                             " OR long_text LIKE ? ESCAPE '\\') ORDER BY start LIMIT ?"));
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    q.addBindValue(pattern);
    q.addBindValue(pattern);
    q.addBindValue(pattern);
    q.addBindValue(limit);
    if (q.exec()) {
        while (q.next())
            list << eventFromQuery(q);
    }
    return list;
}

void EpgStore::pruneOld()
{
    prune(QDateTime::currentDateTimeUtc().addSecs(-6 * 3600));
}

void EpgStore::prune(const QDateTime &before)
{
    QSqlDatabase d = db();
    if (!d.isOpen())
        return;
    QSqlQuery q(d);
    q.prepare(QStringLiteral("DELETE FROM events WHERE start + duration < ?"));
    q.addBindValue(before.toSecsSinceEpoch());
    q.exec();
    m_cache.clear();
}

QString EpgStore::genreName(int genre)
{
    // EN 300 468 table 29, level 1.
    switch (genre) {
    case 0x1: return tr("Film / Drama");
    case 0x2: return tr("News / Current affairs");
    case 0x3: return tr("Show / Game show");
    case 0x4: return tr("Sports");
    case 0x5: return tr("Children / Youth");
    case 0x6: return tr("Music / Ballet / Dance");
    case 0x7: return tr("Arts / Culture");
    case 0x8: return tr("Social / Political / Economics");
    case 0x9: return tr("Education / Science / Factual");
    case 0xA: return tr("Leisure / Hobbies");
    case 0xB: return tr("Special");
    default: return {};
    }
}
