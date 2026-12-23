// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/rtp.h>
#include <satip/signalstatus.h>

#include <QElapsedTimer>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QObject>
#include <QTimer>

#include <memory>

class QUdpSocket;

namespace satip {

struct StreamShared;

// Receives RTP and RTCP, from UDP sockets of its own or fed from an RTSP
// connection, and writes the TS payload in order to the shared buffer.
class RtpReceiver : public QObject
{
    Q_OBJECT

public:
    RtpReceiver(std::shared_ptr<StreamShared> shared, int deadAfterMs, int receiveBufferSize,
                QObject *parent = nullptr);
    ~RtpReceiver() override;

    // An even port for RTP and the next one for RTCP. Starts at firstPort,
    // or at a port the OS picks when it is 0.
    bool bindUnicast(quint16 firstPort, QString *error);
    bool joinMulticast(const QHostAddress &group, quint16 port, const QNetworkInterface &iface, QString *error);
    quint16 rtpPort() const;

    void handleRtp(const char *data, qsizetype size);
    void handleRtcp(const QByteArray &data);

    void start(); // the liveness check
    void stop();  // closes sockets and leaves groups
    void resetSequence();
    // Copies the counters to the shared statistics.
    void publish();

signals:
    void signalStatus(const satip::SignalStatus &status);
    void aliveChanged(bool alive);

private:
    QUdpSocket *makeSocket();
    void readRtp();
    void readRtcp();
    void checkAlive();

    std::shared_ptr<StreamShared> m_shared;
    int m_deadAfterMs;
    int m_receiveBufferSize;
    QUdpSocket *m_rtp = nullptr;
    QUdpSocket *m_rtcp = nullptr;
    QHostAddress m_group;
    QNetworkInterface m_iface;
    RtpReorderBuffer m_reorder;
    quint64 m_bytes = 0;
    quint64 m_rtcpPackets = 0;
    QElapsedTimer m_lastPacket;
    bool m_alive = false;
    QTimer m_check{this};
    QByteArray m_datagram;
};

}
