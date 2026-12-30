// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "streambroker.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QSaveFile>
#include <QTimer>

#include <algorithm>
#include <cstring>

Q_LOGGING_CATEGORY(lcBroker, "qsatip.broker")

using namespace satip;

namespace {

TuneRequest withoutPids(TuneRequest t)
{
    t.pids.reset();
    t.addpids.reset();
    t.delpids.reset();
    return t;
}

}

StreamLease::StreamLease(StreamBroker *broker, const QString &label, const TuneRequest &tune)
    : QObject(broker), m_broker(broker), m_label(label), m_tune(tune), m_buffer(std::make_shared<TsBuffer>())
{
}

StreamLease::~StreamLease() = default;

StreamBroker::StreamBroker(QObject *parent, const QString &journal) : QObject(parent), m_journal(journal)
{
    if (m_journal.isEmpty())
        return;
    QDir().mkpath(QFileInfo(m_journal).path());
    m_journalLock = std::make_unique<QLockFile>(m_journal + QStringLiteral(".lock"));
    m_journalLock->setStaleLockTime(0);
    if (m_journalLock->tryLock(0))
        endLeftSessions();
    else
        m_journal.clear();
}

StreamBroker::~StreamBroker()
{
    for (const auto &s : std::as_const(m_sessions))
        delete s->stream;
    for (const auto &s : std::as_const(m_closing))
        delete s;
    m_open.clear();
    saveJournal();
}

void StreamBroker::endLeftSessions()
{
    QFile file(m_journal);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonArray left = QJsonDocument::fromJson(file.readAll()).array();
    file.close();
    saveJournal();
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (const QJsonValue &v : left) {
        const QJsonObject o = v.toObject();
        Stream::Options options;
        options.host = o.value(QStringLiteral("host")).toString();
        options.rtspPort = quint16(o.value(QStringLiteral("port")).toInt(554));
        options.requestTimeoutMs = 2000;
        const QByteArray session = o.value(QStringLiteral("session")).toString().toLatin1();
        const QDateTime opened = QDateTime::fromString(o.value(QStringLiteral("opened")).toString(), Qt::ISODate);
        // The server dropped it long ago, and may use the number again.
        if (options.host.isEmpty() || session.isEmpty() || !opened.isValid() || opened.secsTo(now) > 24 * 3600)
            continue;
        qCInfo(lcBroker) << "ending a session left on" << options.host;
        m_ending << options.host;
        Stream::endSession(options, o.value(QStringLiteral("stream")).toInt(), session, this,
                           [this, host = options.host] {
                               m_ending.removeOne(host);
                               openPending();
                           });
    }
}

void StreamBroker::keepJournal(Stream *stream)
{
    if (m_journal.isEmpty())
        return;
    // With the stream as context, as closeSession() disconnects the broker
    // before the session has ended.
    connect(stream, &Stream::sessionChanged, stream, [this, stream] {
        if (stream->sessionId().isEmpty() || !stream->streamId())
            return;
        m_open.insert(stream, {{QStringLiteral("host"), stream->options().host},
                               {QStringLiteral("port"), stream->options().rtspPort},
                               {QStringLiteral("stream"), *stream->streamId()},
                               {QStringLiteral("session"), QString::fromLatin1(stream->sessionId())},
                               {QStringLiteral("opened"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}});
        saveJournal();
    });
    connect(stream, &Stream::stateChanged, stream, [this, stream](Stream::State state) {
        if ((state == Stream::State::Idle || state == Stream::State::Failed) && m_open.remove(stream))
            saveJournal();
    });
}

void StreamBroker::saveJournal() const
{
    if (m_journal.isEmpty())
        return;
    if (m_open.isEmpty()) {
        QFile::remove(m_journal);
        return;
    }
    QJsonArray list;
    for (const QJsonObject &o : m_open)
        list << o;
    QSaveFile file(m_journal);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(list).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

QString StreamBroker::transponderKey(const Stream::Options &options, const TuneRequest &tune)
{
    return QStringLiteral("%1|%2|%3|%4")
        .arg(options.host)
        .arg(int(options.transport))
        .arg(options.joinStreamId.value_or(-1))
        .arg(withoutPids(tune).toQuery());
}

StreamBroker::Session *StreamBroker::sessionOf(const StreamLease *lease)
{
    for (const auto &s : std::as_const(m_sessions)) {
        if (s->leases.contains(lease))
            return s.get();
    }
    return nullptr;
}

void StreamBroker::setPinnedFrontend(const QString &host, std::optional<int> frontend)
{
    if (frontend)
        m_pins.insert(host, frontend);
    else
        m_pins.remove(host);
}

TuneRequest StreamBroker::pinned(const Stream::Options &options, TuneRequest tune) const
{
    if (const auto fe = m_pins.value(options.host))
        tune.fe = fe;
    return tune;
}

StreamLease *StreamBroker::acquire(const Stream::Options &options, const TuneRequest &tune, const QString &label,
                                   StreamLease *replace)
{
    return acquire(QList<Stream::Options>{options}, tune, label, replace);
}

StreamLease *StreamBroker::acquire(const QList<Stream::Options> &candidates, const TuneRequest &requested,
                                   const QString &label, StreamLease *replace)
{
    Q_ASSERT(!candidates.isEmpty());
    const Stream::Options &options = candidates.first();
    const TuneRequest tune = pinned(options, requested);
    auto *lease = new StreamLease(this, label, tune);
    // Multicast groups and joined streams are not ours to retune or share.
    const bool shareable = options.transport != Stream::Transport::MulticastReceive && !options.joinStreamId;
    // The session keys this transponder would have on each candidate.
    QStringList keys;
    for (const Stream::Options &o : candidates)
        keys << transponderKey(o, pinned(o, requested));
    const QString key = keys.first();

    // A failed session does not come back; it needs a new one.
    const auto usable = [&](const Session *s) {
        return shareable && keys.contains(s->key) && s->stream && s->stream->state() != Stream::State::Failed;
    };

    Session *old = replace ? sessionOf(replace) : nullptr;
    if (old && usable(old)) {
        // Same transponder: only the PIDs change. Attach first, or the
        // session would close with its last lease gone.
        old->leases << lease;
        lease->m_stream = old->stream;
        detach(old, replace);
        replace->deleteLater();
        return lease;
    }
    for (const auto &s : std::as_const(m_sessions)) {
        if (usable(s.get())) {
            if (old)
                release(replace);
            attach(s.get(), lease);
            return lease;
        }
    }
    // Another transponder gets a new session, opened once the old one is torn
    // down: some tuners don't lock when a running session is retuned.
    if (old)
        release(replace);
    Session *s = createSession(options, tune);
    s->candidates = candidates.mid(1);
    attach(s, lease);
    openPending();
    return lease;
}

void StreamBroker::release(StreamLease *lease)
{
    if (!lease)
        return;
    if (Session *s = sessionOf(lease))
        detach(s, lease);
    lease->deleteLater();
}

QStringList StreamBroker::holders(const QString &host, const StreamLease *except) const
{
    return holders(QStringList{host}, except);
}

QStringList StreamBroker::holders(const QStringList &hosts, const StreamLease *except) const
{
    QStringList list;
    for (const auto &s : m_sessions) {
        if (!hosts.contains(s->options.host))
            continue;
        for (const auto &l : s->leases) {
            if (l && l != except)
                list << l->label();
        }
    }
    return list;
}

StreamBroker::Session *StreamBroker::createSession(const Stream::Options &options, const TuneRequest &tune)
{
    auto session = std::make_shared<Session>();
    session->options = options;
    session->tune = withoutPids(tune);
    session->key = transponderKey(options, tune);
    Session *s = session.get();
    m_sessions << session;
    startStream(s);
    qCDebug(lcBroker) << "new session" << s->key;
    return s;
}

void StreamBroker::startStream(Session *s)
{
    s->stream = new Stream(s->options, this);
    Stream *stream = s->stream;
    keepJournal(stream);
    connect(stream, &Stream::readyRead, this, [this, s] { dispatch(s); });
    connect(stream, &Stream::stateChanged, this, [this, s](Stream::State state) {
        if (state == Stream::State::Playing) {
            // The leases changed while the session was set up.
            if (s->requested.toQuery() != s->sent) {
                s->sent = s->requested.toQuery();
                s->stream->retune(s->requested);
                return;
            }
            markReady(s);
        }
        else if (state == Stream::State::Failed && !tryNextServer(s, s->stream->lastError()))
            failAll(s, s->stream->lastError());
    });
    connect(stream, &Stream::retuned, this, [this, s] { markReady(s); });
    connect(stream, &Stream::errorOccurred, this, [s](const Error &e) {
        // A refused retune: the leases still waiting for it fail, the others keep playing.
        if (s->stream && s->stream->state() == Stream::State::Playing) {
            for (const auto &l : std::as_const(s->leases)) {
                if (l && !l->m_ready)
                    emit l->failed(e);
            }
        }
    });
}

bool StreamBroker::tryNextServer(Session *s, const Error &error)
{
    const bool busy = error.kind == Error::Kind::ServiceUnavailable || error.kind == Error::Kind::NotEnoughBandwidth;
    const bool unreachable = error.kind == Error::Kind::Network || error.kind == Error::Kind::Timeout;
    if (s->candidates.isEmpty() || !(busy || unreachable))
        return false;
    // Only before anything played: a session that ran keeps its server.
    for (const auto &l : std::as_const(s->leases)) {
        if (l && l->m_ready)
            return false;
    }
    Stream *failed = s->stream;
    failed->disconnect(this);
    failed->deleteLater();
    s->options = s->candidates.takeFirst();
    s->tune = withoutPids(pinned(s->options, s->tune));
    if (!pinnedFrontend(s->options.host))
        s->tune.fe.reset();
    s->key = transponderKey(s->options, s->tune);
    s->opened = false;
    s->requested = {};
    qCInfo(lcBroker) << "trying" << s->options.host << "after" << error.message;
    startStream(s);
    for (const auto &l : std::as_const(s->leases)) {
        if (l)
            l->m_stream = s->stream;
    }
    updatePids(s);
    QTimer::singleShot(0, this, [this] { openPending(); });
    return true;
}

void StreamBroker::attach(Session *s, StreamLease *lease)
{
    s->leases << lease;
    lease->m_stream = s->stream;
    updatePids(s);
}

void StreamBroker::detach(Session *s, StreamLease *lease)
{
    s->leases.removeAll(lease);
    s->leases.removeAll(nullptr);
    lease->m_stream = nullptr;
    lease->m_ready = false;
    if (s->leases.isEmpty())
        closeSession(s);
    else
        updatePids(s);
}

void StreamBroker::addPids(StreamLease *lease, const QList<quint16> &pids)
{
    Session *s = sessionOf(lease);
    auto &own = lease->m_tune.pids;
    if (!s || !own || own->mode == PidList::Mode::All)
        return;
    for (quint16 pid : pids) {
        if (!own->pids.contains(pid))
            own->pids << pid;
    }
    updatePids(s);
}

void StreamBroker::updatePids(Session *s)
{
    // The union of what the leases ask for; "all" wins.
    TuneRequest request = s->tune;
    bool all = false;
    QList<quint16> pids;
    for (const auto &l : std::as_const(s->leases)) {
        if (!l)
            continue;
        const auto &p = l->m_tune.pids;
        if (!p || p->mode == PidList::Mode::All) {
            all = true;
            continue;
        }
        for (quint16 pid : p->pids) {
            if (!pids.contains(pid))
                pids << pid;
        }
    }
    if (all)
        request.pids = PidList::all();
    else {
        std::sort(pids.begin(), pids.end());
        request.pids = PidList::of(pids);
    }
    if (!s->stream)
        return;
    if (s->opened && request.toQuery() == s->requested.toQuery()) {
        // Nothing new to ask for: a lease that joined is ready at once.
        if (s->stream->state() == Stream::State::Playing)
            QTimer::singleShot(0, this, [this, s] { markReady(s); });
        return;
    }
    s->requested = request;
    for (const auto &l : std::as_const(s->leases)) {
        if (l)
            l->m_ready = l->m_ready && s->opened;
    }
    if (!s->opened)
        return; // opened by openPending()
    // New leases become ready with the retune; the others stay ready. While
    // the session is still set up, the retune waits until it plays.
    if (s->stream->state() == Stream::State::Playing) {
        s->sent = request.toQuery();
        s->stream->retune(request);
    }
}

void StreamBroker::openPending()
{
    for (const auto &s : std::as_const(m_sessions)) {
        if (s->opened || !s->stream)
            continue;
        const bool waiting = std::any_of(m_closing.cbegin(), m_closing.cend(), [&s](const QPointer<Stream> &c) {
            return c && c->options().host == s->options.host;
        });
        if (waiting || m_ending.contains(s->options.host))
            continue;
        s->opened = true;
        s->sent = s->requested.toQuery();
        qCDebug(lcBroker) << "open" << s->sent;
        s->stream->open(s->requested);
    }
}

void StreamBroker::dispatch(Session *s)
{
    if (!s->stream)
        return;
    QByteArray data = s->stream->readAll();
    if (data.isEmpty())
        return;
    // A packet may come twice (ISO/IEC 13818-1, 2.4.3.3); the copy goes.
    // Some servers send every packet of a PID twice after a retune.
    {
        QByteArray kept;
        kept.reserve(data.size());
        const int count = int(data.size() / TsBuffer::TsPacketSize);
        for (int i = 0; i < count; ++i) {
            const char *p = data.constData() + i * TsBuffer::TsPacketSize;
            const quint16 pid = quint16((uchar(p[1]) & 0x1f) << 8 | uchar(p[2]));
            const bool payload = uchar(p[3]) & 0x10;
            if (pid != 0x1fff && payload) {
                QByteArray &last = s->lastPacket[pid];
                if (last.size() == TsBuffer::TsPacketSize && std::memcmp(last.constData(), p, TsBuffer::TsPacketSize) == 0)
                    continue;
                if (last.size() != TsBuffer::TsPacketSize)
                    last.resize(TsBuffer::TsPacketSize);
                std::memcpy(last.data(), p, TsBuffer::TsPacketSize);
            }
            kept.append(p, TsBuffer::TsPacketSize);
        }
        data = kept;
    }
    QList<StreamLease *> leases;
    for (const auto &l : std::as_const(s->leases)) {
        if (l && l->m_ready)
            leases << l;
    }
    if (leases.size() == 1 && (!leases[0]->m_tune.pids || leases[0]->m_tune.pids->mode == PidList::Mode::All)) {
        leases[0]->m_buffer->write(data.constData(), data.size());
        return;
    }
    // Sort the packets out per lease. Also when alone: around a retune the
    // server may still send PIDs of the old request.
    QList<QByteArray> out(leases.size());
    const int packets = int(data.size() / TsBuffer::TsPacketSize);
    for (int i = 0; i < packets; ++i) {
        const char *p = data.constData() + i * TsBuffer::TsPacketSize;
        const quint16 pid = quint16((uchar(p[1]) & 0x1f) << 8 | uchar(p[2]));
        for (int k = 0; k < leases.size(); ++k) {
            const auto &pl = leases[k]->m_tune.pids;
            if (!pl || pl->mode == PidList::Mode::All || pl->pids.contains(pid))
                out[k].append(p, TsBuffer::TsPacketSize);
        }
    }
    for (int k = 0; k < leases.size(); ++k) {
        if (!out[k].isEmpty())
            leases[k]->m_buffer->write(out[k].constData(), out[k].size());
    }
}

void StreamBroker::markReady(Session *s)
{
    for (const auto &l : std::as_const(s->leases)) {
        if (l && !l->m_ready) {
            l->m_ready = true;
            emit l->ready();
        }
    }
}

void StreamBroker::failAll(Session *s, const Error &error)
{
    const auto leases = s->leases;
    for (const auto &l : leases) {
        if (l)
            emit l->failed(error);
    }
}

void StreamBroker::closeSession(Session *s)
{
    Stream *stream = s->stream;
    const auto it = std::find_if(m_sessions.begin(), m_sessions.end(), [s](const auto &p) { return p.get() == s; });
    std::shared_ptr<Session> keep = it != m_sessions.end() ? *it : nullptr;
    if (it != m_sessions.end())
        m_sessions.erase(it);
    if (!stream) {
        openPending();
        return;
    }
    stream->disconnect(this);
    qCDebug(lcBroker) << "close session" << s->key;
    if (stream->state() == Stream::State::Idle || stream->state() == Stream::State::Failed) {
        stream->deleteLater();
        QTimer::singleShot(0, this, [this] { openPending(); });
        return;
    }
    m_closing << stream;
    auto done = [this, stream] {
        m_closing.removeAll(stream);
        m_closing.removeAll(nullptr);
        stream->deleteLater();
        QTimer::singleShot(0, this, [this] { openPending(); });
    };
    connect(stream, &Stream::stateChanged, this, [done](Stream::State st) {
        if (st == Stream::State::Idle || st == Stream::State::Failed)
            done();
    });
    // Do not wait for ever on a server that does not answer the TEARDOWN.
    QTimer::singleShot(3000, stream, done);
    stream->close();
}
