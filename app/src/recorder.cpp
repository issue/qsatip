// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "recorder.h"
#include "streambroker.h"

#include <parts.h>

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUuid>

Q_LOGGING_CATEGORY(lcRec, "qsatip.recorder")

using namespace satip;
using namespace Qt::StringLiterals;

namespace {

constexpr int RetrySeconds = 30;
constexpr int StallSeconds = 20;
// FAT32, the usual format of USB drives, takes no larger files.
constexpr qint64 FatFileLimit = (Q_INT64_C(1) << 32) - 1;

QString partFile(const QString &file, int n)
{
    return QString::fromStdString(partPath(file.toStdString(), n));
}

QStringList partFiles(const QString &file)
{
    QStringList list;
    for (QString part = file; QFile::exists(part); part = partFile(file, int(list.size()) + 1))
        list << part;
    return list;
}

qint64 totalSize(const QString &file)
{
    qint64 sum = 0;
    for (const QString &part : partFiles(file))
        sum += QFileInfo(part).size();
    return sum;
}

// The largest file the drive takes, 0 for no limit.
qint64 fileLimit(const QString &path)
{
    const QByteArray type = QStorageInfo(QFileInfo(path).path()).fileSystemType().toLower();
    // Android shows "fuse", whatever the drive has.
    static const QList<QByteArray> fat{"vfat", "msdos", "fat", "fat32", "fuse", "sdcardfs"};
    return fat.contains(type) ? FatFileLimit : 0;
}

QString stateName(Recording::State s)
{
    switch (s) {
    case Recording::State::Scheduled: return u"scheduled"_s;
    case Recording::State::Recording: return u"recording"_s;
    case Recording::State::Done: return u"done"_s;
    case Recording::State::Failed: return u"failed"_s;
    case Recording::State::Missed: return u"missed"_s;
    }
    return {};
}

Recording::State stateFromName(const QString &s)
{
    if (s == u"recording")
        return Recording::State::Recording;
    if (s == u"done")
        return Recording::State::Done;
    if (s == u"failed")
        return Recording::State::Failed;
    if (s == u"missed")
        return Recording::State::Missed;
    return Recording::State::Scheduled;
}

QString defaultFolder()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (base.isEmpty())
        base = QDir::homePath();
    return base + u"/qsatip"_s;
}

// Characters that are not allowed in file names on one of the platforms.
QString safeName(QString s)
{
    static const QString bad = u"<>:\"/\\|?*"_s;
    for (QChar &c : s) {
        if (bad.contains(c) || c.unicode() < 32)
            c = u'_';
    }
    return s.trimmed().left(120);
}

}

Recorder::Recorder(StreamBroker *broker, Resolver resolver, const QString &storePath, QObject *parent)
    : QObject(parent), m_broker(broker), m_resolver(std::move(resolver)), m_storePath(storePath)
{
    if (!m_storePath.isEmpty()) {
        QSettings settings;
        m_folder = settings.value(u"recording/folder"_s, defaultFolder()).toString();
        m_padBefore = settings.value(u"recording/padBefore"_s, 2).toInt() * 60;
        m_padAfter = settings.value(u"recording/padAfter"_s, 5).toInt() * 60;
        load();
    } else {
        m_folder = QDir::tempPath();
        m_padBefore = m_padAfter = 0;
    }
    // Recordings that ran when the app was killed go on if there is time left, else they are
    // cut short; planned ones whose time passed are missed.
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (Recording &r : m_list) {
        if (r.state == Recording::State::Recording && r.recordUntil() <= now) {
            r.state = r.bytes > 0 || totalSize(r.file) > 0 ? Recording::State::Done : Recording::State::Failed;
            r.error = tr("Stopped when the app quit");
        } else if (r.state == Recording::State::Scheduled && r.recordUntil() <= now) {
            r.state = Recording::State::Missed;
            r.error = tr("The app was not running");
        }
    }
    m_checkTimer.setInterval(5000);
    connect(&m_checkTimer, &QTimer::timeout, this, [this] { check(); });
    m_checkTimer.start();
    m_drainTimer.setInterval(250);
    connect(&m_drainTimer, &QTimer::timeout, this, &Recorder::drain);
    QTimer::singleShot(0, this, [this] { check(); });
}

Recorder::~Recorder()
{
    for (Recording &r : m_list) {
        if (r.state == Recording::State::Recording)
            finish(r, Recording::State::Done, tr("Stopped when the app quit"));
    }
    save();
}

void Recorder::setFolder(const QString &folder)
{
    if (folder == m_folder || folder.isEmpty())
        return;
    m_folder = folder;
    QSettings().setValue(u"recording/folder"_s, folder);
    emit folderChanged();
}

void Recorder::setPadBeforeMinutes(int minutes)
{
    m_padBefore = qBound(0, minutes, 60) * 60;
    QSettings().setValue(u"recording/padBefore"_s, m_padBefore / 60);
    emit folderChanged();
}

void Recorder::setPadAfterMinutes(int minutes)
{
    m_padAfter = qBound(0, minutes, 120) * 60;
    QSettings().setValue(u"recording/padAfter"_s, m_padAfter / 60);
    emit folderChanged();
}

QVariantList Recorder::recordings() const
{
    QVariantList out;
    // Running first, then planned by time, then the finished ones newest first.
    QList<const Recording *> sorted;
    for (const Recording &r : m_list)
        sorted << &r;
    auto rank = [](const Recording *r) {
        return r->state == Recording::State::Recording ? 0 : r->state == Recording::State::Scheduled ? 1 : 2;
    };
    std::stable_sort(sorted.begin(), sorted.end(), [&rank](const Recording *a, const Recording *b) {
        if (rank(a) != rank(b))
            return rank(a) < rank(b);
        return rank(a) == 2 ? a->start > b->start : a->start < b->start;
    });
    for (const Recording *r : std::as_const(sorted)) {
        const auto a = m_active.value(r->id);
        out << QVariantMap{{u"id"_s, r->id},
                           {u"channelKey"_s, r->channelKey},
                           {u"channel"_s, r->channelName},
                           {u"title"_s, r->title},
                           {u"description"_s, r->description},
                           {u"startMs"_s, r->start.toMSecsSinceEpoch()},
                           {u"endMs"_s, r->end.toMSecsSinceEpoch()},
                           {u"state"_s, stateName(r->state)},
                           {u"file"_s, r->file},
                           {u"files"_s, r->file.isEmpty() ? QStringList() : partFiles(r->file)},
                           {u"error"_s, r->error},
                           {u"bytes"_s, double(r->bytes)},
                           {u"waiting"_s, r->state == Recording::State::Recording && !(a && a->file)}};
    }
    return out;
}

int Recorder::activeCount() const
{
    return int(std::count_if(m_list.cbegin(), m_list.cend(),
                             [](const Recording &r) { return r.state == Recording::State::Recording; }));
}

QDateTime Recorder::nextStart() const
{
    QDateTime next;
    for (const Recording &r : m_list) {
        if (r.state == Recording::State::Scheduled && (!next.isValid() || r.recordFrom() < next))
            next = r.recordFrom();
    }
    return next;
}

Recording *Recorder::find(const QString &id)
{
    for (Recording &r : m_list) {
        if (r.id == id)
            return &r;
    }
    return nullptr;
}

QString Recorder::schedule(const QString &channelKey, const QString &channelName, const QString &title,
                           const QString &description, const QDateTime &start, const QDateTime &end, bool pad)
{
    if (!start.isValid() || !end.isValid() || end <= start)
        return {};
    for (const Recording &r : std::as_const(m_list)) {
        if (r.channelKey == channelKey && (r.state == Recording::State::Scheduled || r.state == Recording::State::Recording)
            && r.start < end && start < r.end)
            return {};
    }
    Recording r;
    r.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    r.channelKey = channelKey;
    r.channelName = channelName;
    r.title = title.isEmpty() ? channelName : title;
    r.description = description;
    r.start = start.toUTC();
    r.end = end.toUTC();
    if (pad) {
        r.padBefore = m_padBefore;
        r.padAfter = m_padAfter;
    }
    m_list << r;
    qCInfo(lcRec) << "planned" << r.title << r.start << r.end;
    save();
    emit changed();
    QTimer::singleShot(0, this, [this] { check(); });
    return r.id;
}

void Recorder::stop(const QString &id)
{
    Recording *r = find(id);
    if (!r)
        return;
    if (r->state == Recording::State::Recording)
        finish(*r, Recording::State::Done);
    else if (r->state == Recording::State::Scheduled)
        remove(id, false);
}

void Recorder::remove(const QString &id, bool deleteFile)
{
    Recording *r = find(id);
    if (!r)
        return;
    if (r->state == Recording::State::Recording)
        finish(*r, Recording::State::Done);
    if (deleteFile && !r->file.isEmpty()) {
        for (const QString &part : partFiles(r->file))
            QFile::remove(part);
        QFile::remove(r->file + u".json"_s);
    }
    m_list.removeIf([&id](const Recording &x) { return x.id == id; });
    save();
    emit changed();
}

bool Recorder::copied(const QString &id, const QString &file)
{
    const Recording *r = find(id);
    if (!r || r->state == Recording::State::Recording || file == r->file || totalSize(file) <= 0)
        return false;
    Recording copy = *r;
    copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    copy.file = file;
    copy.bytes = totalSize(file);
    writeSidecar(copy);
    m_list << copy;
    save();
    emit changed();
    return true;
}

bool Recorder::moved(const QString &id, const QString &file)
{
    Recording *r = find(id);
    if (!r || r->state == Recording::State::Recording || file == r->file || totalSize(file) <= 0
        || totalSize(file) != totalSize(r->file))
        return false;
    const QString old = std::exchange(r->file, file);
    writeSidecar(*r);
    save();
    for (const QString &part : partFiles(old))
        QFile::remove(part);
    QFile::remove(old + u".json"_s);
    emit changed();
    return true;
}

bool Recorder::rename(const QString &id, const QString &name)
{
    Recording *r = find(id);
    const QString clean = safeName(name);
    if (!r || clean.isEmpty())
        return false;
    if (!r->file.isEmpty() && r->state != Recording::State::Recording) {
        const QFileInfo fi(r->file);
        const QString target = fi.dir().filePath(clean + u".ts"_s);
        if (target != r->file) {
            if (QFile::exists(target) || QFile::exists(partFile(target, 2)))
                return false;
            const int count = int(partFiles(r->file).size());
            for (int n = 1; n <= count || n == 1; ++n) {
                if (QFile::rename(partFile(r->file, n), partFile(target, n)))
                    continue;
                while (--n > 0)
                    QFile::rename(partFile(target, n), partFile(r->file, n));
                return false;
            }
            QFile::rename(r->file + u".json"_s, target + u".json"_s);
            r->file = target;
        }
    }
    r->title = name.trimmed();
    if (r->state != Recording::State::Recording && r->state != Recording::State::Scheduled)
        writeSidecar(*r);
    save();
    emit changed();
    return true;
}

void Recorder::retry(const QString &id)
{
    if (const auto a = m_active.value(id))
        a->lastTry = {};
    check();
}

bool Recorder::isRecording(const QString &channelKey) const
{
    return !recordingId(channelKey).isEmpty();
}

QString Recorder::recordingId(const QString &channelKey) const
{
    for (const Recording &r : m_list) {
        if (r.channelKey == channelKey && r.state == Recording::State::Recording)
            return r.id;
    }
    return {};
}

void Recorder::check(const QDateTime &now)
{
    bool dirty = false;
    for (Recording &r : m_list) {
        if (r.state == Recording::State::Scheduled && r.recordFrom() <= now) {
            if (r.recordUntil() <= now) {
                r.state = Recording::State::Missed;
                dirty = true;
                continue;
            }
            r.state = Recording::State::Recording;
            dirty = true;
            begin(r);
        } else if (r.state == Recording::State::Recording) {
            if (r.recordUntil() <= now) {
                const bool wrote = r.bytes > 0;
                finish(r, wrote ? Recording::State::Done : Recording::State::Failed,
                       wrote || !r.error.isEmpty() ? r.error : tr("No data"));
                continue;
            }
            const auto a = m_active.value(r.id);
            // Data stopped (the server went away or restarted): start over, into the same file.
            if (a && a->lease && a->file && a->lastData.isValid() && a->lastData.secsTo(now) >= StallSeconds) {
                qCInfo(lcRec) << "no data for" << r.title << "- setting up again";
                m_broker->release(a->lease);
                a->lease.clear();
                a->file->close();
                a->file.reset();
                a->lastData = {};
                r.error = tr("Interrupted, trying again");
                a->lastTry = now.addSecs(-RetrySeconds + 5);
                dirty = true;
                continue;
            }
            if (!a || (!a->lease && a->lastTry.secsTo(now) >= RetrySeconds) || (!a->lease && !a->lastTry.isValid()))
                begin(r);
        }
    }
    // The sizes of running recordings.
    if (dirty || !m_active.isEmpty()) {
        if (dirty)
            save();
        emit changed();
    }
}

void Recorder::begin(Recording &r)
{
    auto &a = m_active[r.id];
    if (!a)
        a = std::make_shared<Active>();
    a->lastTry = QDateTime::currentDateTimeUtc();
    if (a->lease)
        return;
    const std::optional<RecordingSource> source = m_resolver(r.channelKey);
    if (!source) {
        // Just started, the app may not have found the server yet.
        r.error = tr("The channel is not available");
        a->lastTry = a->lastTry.addSecs(-RetrySeconds + 5);
        return;
    }
    TuneRequest tune = source->tune;
    // PAT and SDT with the service's own PIDs, so players find it and its name.
    if (tune.pids && tune.pids->mode == PidList::Mode::List) {
        for (quint16 pid : {quint16(0), quint16(0x11)}) {
            if (!tune.pids->pids.contains(pid))
                tune.pids->pids << pid;
        }
    }
    const QString id = r.id;
    StreamLease *lease = m_broker->acquire(QList<Stream::Options>{source->options} + source->fallbacks, tune,
                                           tr("Recording “%1”").arg(r.title));
    a->lease = lease;
    qCInfo(lcRec) << "start" << r.title << tune.toQuery();
    connect(lease, &StreamLease::ready, this, [this, id] {
        Recording *r = find(id);
        const auto a = m_active.value(id);
        if (!r || !a || a->file)
            return;
        const bool resumed = !r->file.isEmpty();
        if (!resumed)
            r->file = fileNameFor(*r);
        QDir().mkpath(QFileInfo(r->file).path());
        // Appends when a recording comes back after a tuner conflict.
        a->part = qMax(1, int(partFiles(r->file).size()));
        auto file = std::make_unique<QFile>(partFile(r->file, a->part));
        if (!file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Unbuffered)) {
            // It began on a drive that is gone.
            if (resumed && !QFile::exists(r->file)) {
                QTimer::singleShot(0, this, [this, id] { continueElsewhere(id); });
                return;
            }
            finish(*r, Recording::State::Failed, file->errorString());
            return;
        }
        a->file = std::move(file);
        a->limit = m_fileLimit ? m_fileLimit : fileLimit(r->file);
        r->bytes = totalSize(r->file);
        a->lastData = QDateTime::currentDateTimeUtc();
        a->conflictReported = false;
        r->error.clear();
        writeSidecar(*r);
        m_drainTimer.start();
        save();
        emit changed();
    });
    connect(lease, &StreamLease::failed, this, [this, id](const Error &e) {
        Recording *r = find(id);
        const auto a = m_active.value(id);
        if (!r || !a || !a->lease)
            return;
        QStringList hosts;
        if (const auto source = m_resolver(r->channelKey)) {
            hosts << source->options.host;
            for (const Stream::Options &o : source->fallbacks)
                hosts << o.host;
        }
        const QStringList holders = m_broker->holders(hosts, a->lease);
        m_broker->release(a->lease);
        a->lease.clear();
        if (a->file) {
            a->file->close();
            a->file.reset();
        }
        const bool busy = e.kind == Error::Kind::ServiceUnavailable || e.kind == Error::Kind::NotEnoughBandwidth;
        r->error = busy ? tr("No free tuner") : e.message;
        qCInfo(lcRec) << "no stream for" << r->title << e.message << holders;
        if (busy && !a->conflictReported) {
            a->conflictReported = true;
            emit conflict(id, r->title, holders);
        } else if (!busy) {
            emit message(tr("Recording “%1”: %2").arg(r->title, e.message));
        }
        save();
        emit changed();
    });
}

void Recorder::finish(Recording &r, Recording::State state, const QString &error)
{
    const auto a = m_active.take(r.id);
    if (a) {
        drain();
        if (a->lease)
            m_broker->release(a->lease);
        if (a->file) {
            a->file->close();
            r.bytes = totalSize(r.file);
        }
    }
    r.state = state;
    if (!error.isEmpty())
        r.error = error;
    if (!r.file.isEmpty() && totalSize(r.file) > 0)
        writeSidecar(r);
    qCInfo(lcRec) << "finished" << r.title << stateName(state) << r.bytes << r.error;
    if (m_active.isEmpty())
        m_drainTimer.stop();
    save();
    emit changed();
}

void Recorder::drain()
{
    for (auto it = m_active.cbegin(); it != m_active.cend(); ++it) {
        const auto &a = it.value();
        if (!a->lease || !a->file)
            continue;
        const QByteArray data = a->lease->buffer()->readAll();
        if (data.isEmpty())
            continue;
        Recording *r = find(it.key());
        if (!r)
            continue;
        if (!write(*a, *r, data)) {
            const QString err = a->file->errorString();
            const bool gone = r->bytes > 0 && !QFile::exists(r->file);
            QTimer::singleShot(0, this, [this, id = r->id, err, gone] {
                if (gone)
                    continueElsewhere(id);
                else if (Recording *r = find(id))
                    finish(*r, Recording::State::Failed, err);
            });
            continue;
        }
        a->lastData = QDateTime::currentDateTimeUtc();
    }
}

bool Recorder::write(Active &a, Recording &r, const QByteArray &data)
{
    qsizetype done = 0;
    while (done < data.size()) {
        const qint64 size = a.file->size();
        const qint64 room = a.limit ? a.limit - size : data.size();
        if (room <= 0) {
            auto next = std::make_unique<QFile>(partFile(r.file, a.part + 1));
            const bool open = next->open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Unbuffered);
            a.file = std::move(next);
            if (!open)
                return false;
            ++a.part;
            qCInfo(lcRec) << r.title << "goes on in" << a.file->fileName();
            continue;
        }
        const qint64 n = a.file->write(data.constData() + done, qMin<qint64>(room, data.size() - done));
        if (n <= 0) {
            // A limit the drive didn't tell of.
            if (size > 0 && size >= FatFileLimit) {
                a.limit = size;
                continue;
            }
            return false;
        }
        done += n;
        r.bytes += n;
    }
    return true;
}

void Recorder::continueElsewhere(const QString &id)
{
    const Recording *r = find(id);
    if (!r || r->state != Recording::State::Recording)
        return;
    Recording next = *r;
    next.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString suffix = u" (%1)"_s.arg(next.part);
    if (next.part > 1 && next.title.endsWith(suffix))
        next.title.chop(suffix.size());
    next.title += u" (%1)"_s.arg(++next.part);
    next.file.clear();
    next.error.clear();
    next.bytes = 0;
    m_list << next;
    // Before the first one ends, so that they share its session.
    begin(m_list.last());
    if (Recording *old = find(id)) {
        old->error.clear();
        finish(*old, Recording::State::Done);
    }
}

// The default folder while the chosen one is on a drive that is not there.
QString Recorder::usableFolder() const
{
    if ((QDir().mkpath(m_folder) && QFileInfo(m_folder).isWritable()) || m_storePath.isEmpty())
        return m_folder;
    return defaultFolder();
}

QString Recorder::fileNameFor(const Recording &r) const
{
    const QDir folder(usableFolder());
    const QString when = r.start.toLocalTime().toString(u"yyyy-MM-dd HHmm"_s);
    const QString base = safeName(r.title == r.channelName ? u"%1 - %2"_s.arg(r.channelName, when)
                                                           : u"%1 - %2 - %3"_s.arg(r.channelName, r.title, when));
    QString path = folder.filePath(base + u".ts"_s);
    for (int n = 2; QFile::exists(path) || QFile::exists(partFile(path, 2)); ++n)
        path = folder.filePath(u"%1 (%2).ts"_s.arg(base).arg(n));
    return path;
}

void Recorder::writeSidecar(const Recording &r) const
{
    if (r.file.isEmpty())
        return;
    QJsonObject o{{u"title"_s, r.title},
                  {u"description"_s, r.description},
                  {u"channel"_s, r.channelName},
                  {u"start"_s, r.start.toString(Qt::ISODate)},
                  {u"end"_s, r.end.toString(Qt::ISODate)}};
    QSaveFile f(r.file + u".json"_s);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(o).toJson());
        f.commit();
    }
}

void Recorder::load()
{
    QFile f(m_storePath);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonArray array = QJsonDocument::fromJson(f.readAll()).array();
    for (const QJsonValue &v : array) {
        const QJsonObject o = v.toObject();
        Recording r;
        r.id = o.value(u"id").toString();
        r.channelKey = o.value(u"channelKey").toString();
        r.channelName = o.value(u"channel").toString();
        r.title = o.value(u"title").toString();
        r.description = o.value(u"description").toString();
        r.start = QDateTime::fromString(o.value(u"start").toString(), Qt::ISODate);
        r.end = QDateTime::fromString(o.value(u"end").toString(), Qt::ISODate);
        r.padBefore = o.value(u"padBefore").toInt();
        r.padAfter = o.value(u"padAfter").toInt();
        r.part = o.value(u"part").toInt(1);
        r.state = stateFromName(o.value(u"state").toString());
        r.file = o.value(u"file").toString();
        // The folder can move: on iOS the app's container changes with updates.
        if (!r.file.isEmpty() && !QFile::exists(r.file)) {
            const QString moved = QDir(m_folder).filePath(QFileInfo(r.file).fileName());
            if (QFile::exists(moved))
                r.file = moved;
        }
        r.error = o.value(u"error").toString();
        r.bytes = qint64(o.value(u"bytes").toDouble());
        if (!r.id.isEmpty() && r.start.isValid() && r.end.isValid())
            m_list << r;
    }
}

void Recorder::save() const
{
    if (m_storePath.isEmpty())
        return;
    QJsonArray array;
    for (const Recording &r : m_list) {
        array << QJsonObject{{u"id"_s, r.id},
                             {u"channelKey"_s, r.channelKey},
                             {u"channel"_s, r.channelName},
                             {u"title"_s, r.title},
                             {u"description"_s, r.description},
                             {u"start"_s, r.start.toString(Qt::ISODate)},
                             {u"end"_s, r.end.toString(Qt::ISODate)},
                             {u"padBefore"_s, r.padBefore},
                             {u"padAfter"_s, r.padAfter},
                             {u"part"_s, r.part},
                             {u"state"_s, stateName(r.state)},
                             {u"file"_s, r.file},
                             {u"error"_s, r.error},
                             {u"bytes"_s, double(r.bytes)}};
    }
    QDir().mkpath(QFileInfo(m_storePath).path());
    QSaveFile f(m_storePath);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(array).toJson());
        f.commit();
    }
}
