// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/error.h>
#include <satip/rtp.h>
#include <satip/satip_export.h>
#include <satip/signalstatus.h>
#include <satip/tsbuffer.h>
#include <satip/tunerequest.h>

#include <QByteArray>
#include <QHostAddress>
#include <QObject>
#include <QString>

#include <functional>
#include <memory>
#include <optional>

class QThread;

namespace satip {

struct StreamShared;
class StreamEngine;

struct SATIP_EXPORT StreamStatistics
{
    quint64 bytes = 0;    // TS bytes handed to the buffer
    RtpCounters rtp;      // zero for HTTP
    quint64 rtcpPackets = 0;
    quint64 bytesDropped = 0; // the reader fell behind and the buffer overflowed
    bool alive = false;       // data or empty RTP packets arrive
    int receiveBufferSize = 0; // what the OS granted for the RTP socket
};

// One stream from a SAT>IP server. Control and receiving run in a thread of
// their own; this object lives in the caller's thread and only forwards.
// Read the TS data with read() when readyRead() is emitted.
class SATIP_EXPORT Stream : public QObject
{
    Q_OBJECT

public:
    enum class Transport {
        RtpUnicast,   // RTSP, RTP/RTCP over UDP to us
        RtpMulticast, // RTSP SETUP of a multicast stream, then join the group
        RtpTcp,       // RTSP with RTP/RTCP interleaved on the RTSP connection
        Http,         // GET http://host/?query (spec 3.5.16)
        MulticastReceive, // join a group only, no RTSP (rtp:// entries in M3U lists)
    };
    Q_ENUM(Transport)

    enum class State { Idle, Opening, Playing, Closing, Failed };
    Q_ENUM(State)

    struct Options
    {
        Transport transport = Transport::RtpUnicast;
        QString host;
        quint16 rtspPort = 554;
        quint16 httpPort = 80;

        // Join this existing stream instead of setting up a new one (spec 3.5.6).
        // The stream cannot be retuned then.
        std::optional<int> joinStreamId;

        // RtpUnicast: the first even port to try for RTP; 0 lets the OS pick.
        quint16 clientPort = 0;

        // RtpMulticast: what to ask the server for; left out when unset.
        // MulticastReceive: the group to join (required).
        QHostAddress multicastGroup;
        quint16 multicastPort = 0;
        std::optional<int> multicastTtl;
        // The network interface to join on, by name; by default the one in
        // the server's subnet.
        QString multicastInterface;

        int requestTimeoutMs = 5000;
        // A 503 is retried this often: a server frees a tuner only a moment
        // after the TEARDOWN of the session that used it.
        int busyRetries = 5;
        int busyRetryDelayMs = 700;
        int deadAfterMs = 2000;
        int receiveBufferSize = 4 * 1024 * 1024;
        qsizetype bufferSize = TsBuffer::DefaultCapacity;
    };

    explicit Stream(const Options &options, QObject *parent = nullptr);
    ~Stream() override; // tears the session down, waiting up to a second

    const Options &options() const { return m_options; }

    void open(const TuneRequest &request);
    // A new query for the running stream, without a new session (spec 3.5.5).
    void retune(const TuneRequest &request);
    void close();

    // Ends a session that was left on the server, as when the program that
    // opened it was killed. done is called once the server answered, or not.
    static void endSession(const Options &options, int streamId, const QByteArray &sessionId, QObject *parent,
                           std::function<void()> done);

    State state() const { return m_state; }
    Error lastError() const { return m_error; }
    std::optional<SignalStatus> signalStatus() const { return m_signal; }
    StreamStatistics statistics() const;
    std::optional<int> streamId() const { return m_streamId; }
    QByteArray sessionId() const { return m_sessionId; }
    QString transportDescription() const { return m_transportText; }

    qint64 read(char *data, qint64 maxSize);
    QByteArray readAll();
    qint64 bytesAvailable() const;
    TsBuffer *buffer() const;
    // The same buffer, kept alive for as long as the handle is held; for
    // readers in other threads that may outlive this object.
    std::shared_ptr<TsBuffer> bufferHandle() const;

signals:
    void stateChanged(satip::Stream::State state);
    void errorOccurred(const satip::Error &error);
    void signalStatusChanged(const satip::SignalStatus &status);
    void aliveChanged(bool alive);
    void retuned();
    void readyRead();
    // sessionId() and streamId() are those of a new session.
    void sessionChanged();

private:
    void setState(State state);

    Options m_options;
    std::shared_ptr<StreamShared> m_shared;
    StreamEngine *m_engine = nullptr;
    QThread *m_thread = nullptr;
    State m_state = State::Idle;
    Error m_error;
    std::optional<SignalStatus> m_signal;
    std::optional<int> m_streamId;
    QByteArray m_sessionId;
    QString m_transportText;
};

}
