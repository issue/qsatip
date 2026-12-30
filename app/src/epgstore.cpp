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
    m_writeTimer.setSingleShot(true);
    m_writeTimer.setInterval(500);
    connect(&m_writeTimer, &QTimer::timeout, this, &EpgStore::writePending);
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
    if (m_thread) {
        QMetaObject::invokeMethod(m_writer, [writer = m_writer, name = m_connection + u'w', batch = m_pending] {
            write(QSqlDatabase::database(name, false), batch);
            QSqlDatabase::database(name, false).close();
            QSqlDatabase::removeDatabase(name);
            delete writer;
            QThread::currentThread()->quit();
        }, Qt::QueuedConnection);
        m_thread->wait();
        delete m_thread;
    }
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
    if (file != QLatin1String(":memory:")) {
        m_thread = new QThread;
        m_thread->setObjectName(QStringLiteral("epg-writer"));
        m_writer = new QObject;
        m_writer->moveToThread(m_thread);
        m_thread->start();
        QMetaObject::invokeMethod(m_writer, [file, name = m_connection + u'w'] {
            QSqlDatabase w = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
            w.setDatabaseName(file);
            if (!w.open())
                qCWarning(lcEpg) << "cannot open" << file << "for writing:" << w.lastError().text();
            QSqlQuery(w).exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
        }, Qt::QueuedConnection);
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
    if (events.isEmpty() || !db().isOpen())
        return;
    m_pending.append({service, events});
    if (!m_thread)
        writePending();
    else if (!m_writing && !m_writeTimer.isActive())
        m_writeTimer.start();
}

void EpgStore::writePending()
{
    const Batch batch = std::exchange(m_pending, {});
    if (!m_thread) {
        written(write(db(), batch));
        return;
    }
    m_writing = true;
    QMetaObject::invokeMethod(m_writer, [this, name = m_connection + u'w', batch] {
        const bool changed = write(QSqlDatabase::database(name, false), batch);
        QMetaObject::invokeMethod(this, [this, changed] { written(changed); }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

void EpgStore::written(bool changed)
{
    m_writing = false;
    if (!m_pending.isEmpty())
        m_writeTimer.start();
    if (changed) {
        m_cache.clear();
        emit this->changed();
    }
}

bool EpgStore::write(QSqlDatabase d, const Batch &batch)
{
    if (!d.isOpen() || batch.isEmpty())
        return false;
    bool changed = false;
    d.transaction();
    // Channels repeat their guide all the time.
    QSqlQuery same(d);
    same.prepare(QStringLiteral("SELECT 1 FROM events WHERE service = ? AND event_id = ? AND start = ? AND duration = ?"
                                " AND title IS ? AND short_text IS ? AND long_text IS ? AND language IS ?"
                                " AND genre = ? AND min_age = ?"));
    QSqlQuery drop(d);
    // A programme that moved or was replaced: what overlaps under another id goes.
    drop.prepare(QStringLiteral("DELETE FROM events WHERE service = ? AND event_id <> ? AND start < ? AND start + duration > ?"));
    QSqlQuery insert(d);
    insert.prepare(QStringLiteral("INSERT OR REPLACE INTO events VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    for (const auto &[service, events] : batch) {
        for (const si::Event &e : events) {
            if (!e.start.isValid() || e.durationSeconds <= 0 || e.name.isEmpty())
                continue;
            const qint64 start = e.start.toSecsSinceEpoch();
            const QVariantList row = {service, e.eventId, start, e.durationSeconds, e.name, e.shortText, e.extendedText,
                                      e.language, e.contentNibbles.isEmpty() ? -1 : int(e.contentNibbles.first() >> 4),
                                      e.minimumAge};
            for (int i = 0; i < row.size(); ++i) {
                same.bindValue(i, row[i]);
                insert.bindValue(i, row[i]);
            }
            const bool known = same.exec() && same.next();
            same.finish();
            if (known)
                continue;
            drop.bindValue(0, service);
            drop.bindValue(1, e.eventId);
            drop.bindValue(2, start + e.durationSeconds);
            drop.bindValue(3, start);
            drop.exec();
            if (insert.exec())
                changed = true;
            else
                qCWarning(lcEpg) << "insert failed:" << insert.lastError().text();
        }
    }
    if (!d.commit()) {
        qCWarning(lcEpg) << "commit failed:" << d.lastError().text();
        d.rollback();
        return false;
    }
    return changed;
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
    if (!m_thread) {
        remove(db(), before);
        m_cache.clear();
        return;
    }
    QMetaObject::invokeMethod(m_writer, [name = m_connection + u'w', before] {
        remove(QSqlDatabase::database(name, false), before);
    }, Qt::QueuedConnection);
}

void EpgStore::remove(QSqlDatabase d, const QDateTime &before)
{
    if (!d.isOpen())
        return;
    QSqlQuery q(d);
    q.prepare(QStringLiteral("DELETE FROM events WHERE start + duration < ?"));
    q.addBindValue(before.toSecsSinceEpoch());
    q.exec();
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
