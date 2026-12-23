// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/rtsp.h>

#include <QObject>
#include <QQueue>
#include <QTimer>

#include <functional>

class QTcpSocket;

namespace satip {

// Sends RTSP requests one at a time over a TCP connection that is opened on
// demand. When the server closed the connection between requests, the next
// request goes out on a new one.
class RtspClient : public QObject
{
    Q_OBJECT

public:
    using Callback = std::function<void(const RtspResponse &response, const Error &error)>;

    RtspClient(const QString &host, quint16 port, int timeoutMs, QObject *parent = nullptr);
    ~RtspClient() override;

    QString host() const { return m_host; }
    quint16 port() const { return m_port; }

    void send(const RtspRequest &request, Callback callback);
    // Drops queued and running requests without calling their callbacks.
    void abort();
    bool isBusy() const { return m_current.has_value() || !m_queue.isEmpty(); }
    void closeConnection() { dropSocket(); }
    bool isConnected() const;

signals:
    // RTP over TCP (RFC 2326 10.12).
    void interleavedFrame(quint8 channel, const QByteArray &data);
    // The connection closed while no request was running.
    void connectionClosed();

private:
    struct Pending
    {
        RtspRequest request;
        Callback callback;
        int cseq = 0;
        bool retried = false;
    };

    void sendNext();
    void writeCurrent();
    void onReadyRead();
    void onDisconnected();
    void finish(const RtspResponse &response, const Error &error);
    void dropSocket();

    QString m_host;
    quint16 m_port;
    int m_timeoutMs;
    QTcpSocket *m_socket = nullptr;
    bool m_socketUsed = false; // a reply came on this connection already
    RtspResponseParser m_parser;
    QQueue<Pending> m_queue;
    std::optional<Pending> m_current;
    bool m_currentGotData = false;
    QTimer m_timer{this};
    int m_cseq = 0;
};

}
