// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/stream.h>

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QLockFile>
#include <QObject>
#include <QPointer>

#include <memory>

class StreamBroker;

// One user of a session: live TV, a recording. Gets the packets of its PIDs
// into a buffer of its own.
class StreamLease : public QObject
{
    Q_OBJECT
public:
    ~StreamLease() override;

    QString label() const { return m_label; }
    satip::Stream *stream() const { return m_stream; }
    satip::TsBuffer *buffer() const { return m_buffer.get(); }
    std::shared_ptr<satip::TsBuffer> bufferHandle() const { return m_buffer; }
    const satip::TuneRequest &tune() const { return m_tune; }
    // Ready: the session plays with this lease's PIDs.
    bool isReady() const { return m_ready; }

signals:
    void ready();
    void failed(const satip::Error &error);

private:
    friend class StreamBroker;
    StreamLease(StreamBroker *broker, const QString &label, const satip::TuneRequest &tune);

    QPointer<StreamBroker> m_broker;
    QString m_label;
    satip::TuneRequest m_tune; // with this lease's PIDs
    QPointer<satip::Stream> m_stream;
    std::shared_ptr<satip::TsBuffer> m_buffer;
    bool m_ready = false;
};

// Owns the sessions. Leases on the same transponder of the same server share
// one session, which asks for all their PIDs: with one tuner, live TV and a
// recording of the same multiplex can run together.
class StreamBroker : public QObject
{
    Q_OBJECT
public:
    // The open sessions are kept in the file journal, so that the next start can
    // end those the app left on a server when it was killed.
    explicit StreamBroker(QObject *parent = nullptr, const QString &journal = QString());
    ~StreamBroker() override;

    // A new lease. With replace, that lease is given up: on the same
    // transponder the session goes on, for another one a new session is set up
    // after the old one is torn down.
    StreamLease *acquire(const satip::Stream::Options &options, const satip::TuneRequest &tune, const QString &label,
                         StreamLease *replace = nullptr);
    // The same with servers to try in turn: the next one is used when a
    // server has no free tuner or cannot be reached. A running session on
    // any of them is shared.
    StreamLease *acquire(const QList<satip::Stream::Options> &candidates, const satip::TuneRequest &tune,
                         const QString &label, StreamLease *replace = nullptr);
    void release(StreamLease *lease);
    // More PIDs for a running lease.
    void addPids(StreamLease *lease, const QList<quint16> &pids);

    // Always ask this server for this frontend (fe=); nullopt for any.
    void setPinnedFrontend(const QString &host, std::optional<int> frontend);
    std::optional<int> pinnedFrontend(const QString &host) const { return m_pins.value(host); }

    // Labels of the leases holding sessions on a host, for conflict messages.
    QStringList holders(const QString &host, const StreamLease *except = nullptr) const;
    QStringList holders(const QStringList &hosts, const StreamLease *except = nullptr) const;
    Q_INVOKABLE int sessionCount() const { return int(m_sessions.size()); }

    static QString transponderKey(const satip::Stream::Options &options, const satip::TuneRequest &tune);

private:
    struct Session
    {
        QPointer<satip::Stream> stream;
        satip::Stream::Options options;
        satip::TuneRequest tune; // without PIDs
        QString key;
        QList<satip::Stream::Options> candidates; // after options, in order
        QList<QPointer<StreamLease>> leases;
        satip::TuneRequest requested; // what the leases need, with PIDs
        QString sent;                 // the query the server last got
        bool opened = false;
        QHash<quint16, QByteArray> lastPacket; // per PID, to drop duplicates
    };

    Session *sessionOf(const StreamLease *lease);
    Session *createSession(const satip::Stream::Options &options, const satip::TuneRequest &tune);
    void startStream(Session *session);
    bool tryNextServer(Session *session, const satip::Error &error);
    satip::TuneRequest pinned(const satip::Stream::Options &options, satip::TuneRequest tune) const;
    void attach(Session *session, StreamLease *lease);
    void detach(Session *session, StreamLease *lease);
    void updatePids(Session *session);
    void dispatch(Session *session);
    void markReady(Session *session);
    void failAll(Session *session, const satip::Error &error);
    void closeSession(Session *session);
    void openPending();
    void endLeftSessions();
    void keepJournal(satip::Stream *stream);
    void saveJournal() const;

    QList<std::shared_ptr<Session>> m_sessions;
    // Streams being torn down: a new session on the same host waits for them,
    // because a server with one tuner refuses it until then.
    QList<QPointer<satip::Stream>> m_closing;
    QHash<QString, std::optional<int>> m_pins;

    QString m_journal;
    std::unique_ptr<QLockFile> m_journalLock; // another running copy of the app has its own sessions
    QHash<const satip::Stream *, QJsonObject> m_open;
    QStringList m_ending; // hosts with a session left from before
};
