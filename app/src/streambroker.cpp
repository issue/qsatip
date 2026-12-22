// SPDX-License-Identifier: GPL-3.0-or-later
#include "streambroker.h"

#include <QHash>
#include <QLoggingCategory>
#include <QTimer>

#include <algorithm>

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

StreamBroker::StreamBroker(QObject *parent) : QObject(parent) {}

StreamBroker::~StreamBroker()
{
    for (const auto &s : std::as_const(m_sessions))
        delete s->stream;
    for (const auto &s : std::as_const(m_closing))
        delete s;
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

StreamLease *StreamBroker::acquire(const Stream::Options &options, const TuneRequest &tune, const QString &label,
                                   StreamLease *replace)
{
    auto *lease = new StreamLease(this, label, tune);
    const QString key = transponderKey(options, tune);
    // Multicast groups and joined streams are not ours to retune or share.
    const bool shareable = options.transport != Stream::Transport::MulticastReceive && !options.joinStreamId;

    Session *old = replace ? sessionOf(replace) : nullptr;
    if (old && old->key == key && shareable) {
        // Same transponder: only the PIDs change. Attach first, or the
        // session would close with its last lease gone.
        old->leases << lease;
        lease->m_stream = old->stream;
        detach(old, replace);
        replace->deleteLater();
        return lease;
    }
    if (shareable) {
        for (const auto &s : std::as_const(m_sessions)) {
            if (s->key == key) {
                if (old)
                    release(replace);
                attach(s.get(), lease);
                return lease;
            }
        }
    }
    // Alone in a session on the same server: retune it in place.
    if (old && shareable && old->leases.size() == 1 && old->opened && old->stream
        && old->options.host == options.host && old->options.transport == options.transport
        && (old->stream->state() == Stream::State::Playing || old->stream->state() == Stream::State::Opening)) {
        old->leases.clear();
        replace->deleteLater();
        old->tune = withoutPids(tune);
        old->key = key;
        old->leases << lease;
        lease->m_stream = old->stream;
        qCDebug(lcBroker) << "retune for" << label << old->tune.toQuery();
        old->requested = {};
        updatePids(old);
        return lease;
    }
    if (old)
        release(replace);
    Session *s = createSession(options, tune);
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
    QStringList list;
    for (const auto &s : m_sessions) {
        if (s->options.host != host)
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
    session->stream = new Stream(options, this);
    Session *s = session.get();
    m_sessions << session;
    Stream *stream = s->stream;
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
        else if (state == Stream::State::Failed)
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
    qCDebug(lcBroker) << "new session" << s->key;
    return s;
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
        if (waiting)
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
    const QByteArray data = s->stream->readAll();
    if (data.isEmpty())
        return;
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
