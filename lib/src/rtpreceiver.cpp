// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "rtpreceiver.h"

#include "logging.h"
#include "streamshared.h"

#include <QRandomGenerator>
#include <QUdpSocket>
#include <QVariant>

namespace satip {

namespace {

constexpr int MaxDatagram = 65536;
constexpr int PortTries = 50;
constexpr qint64 FlushHolesAfterMs = 200;

}

RtpReceiver::RtpReceiver(std::shared_ptr<StreamShared> shared, int deadAfterMs, int receiveBufferSize, QObject *parent)
    : QObject(parent),
      m_shared(std::move(shared)),
      m_deadAfterMs(deadAfterMs),
      m_receiveBufferSize(receiveBufferSize),
      m_reorder([this](const char *data, qsizetype size) {
          m_shared->buffer.write(data, size);
          m_bytes += quint64(size);
      })
{
    m_datagram.resize(MaxDatagram);
    m_check.setInterval(100);
    connect(&m_check, &QTimer::timeout, this, &RtpReceiver::checkAlive);
}

RtpReceiver::~RtpReceiver()
{
    stop();
}

QUdpSocket *RtpReceiver::makeSocket()
{
    auto *socket = new QUdpSocket(this);
    return socket;
}

bool RtpReceiver::bindUnicast(quint16 firstPort, QString *error)
{
    stop();
    quint16 port = firstPort ? (firstPort & ~1) : quint16(0);
    for (int attempt = 0; attempt < PortTries; ++attempt) {
        if (port == 0 || (attempt > 0 && firstPort == 0))
            port = quint16(QRandomGenerator::global()->bounded(20000, 30000) * 2); // 40000-59998
        auto *rtp = makeSocket();
        auto *rtcp = makeSocket();
        if (rtp->bind(QHostAddress::AnyIPv4, port) && rtcp->bind(QHostAddress::AnyIPv4, quint16(port + 1))) {
            m_rtp = rtp;
            m_rtcp = rtcp;
            break;
        }
        delete rtp;
        delete rtcp;
        if (firstPort)
            port += 2;
    }
    if (!m_rtp) {
        if (error)
            *error = QStringLiteral("no free UDP port pair for RTP");
        return false;
    }
    m_rtp->setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, m_receiveBufferSize);
    const int granted = m_rtp->socketOption(QAbstractSocket::ReceiveBufferSizeSocketOption).toInt();
    qCDebug(lcRtp) << "RTP on port" << m_rtp->localPort() << "receive buffer" << granted;
    {
        QMutexLocker lock(&m_shared->mutex);
        m_shared->stats.receiveBufferSize = granted;
    }
    connect(m_rtp, &QUdpSocket::readyRead, this, &RtpReceiver::readRtp);
    connect(m_rtcp, &QUdpSocket::readyRead, this, &RtpReceiver::readRtcp);
    return true;
}

bool RtpReceiver::joinMulticast(const QHostAddress &group, quint16 port, const QNetworkInterface &iface, QString *error)
{
    stop();
    m_rtp = makeSocket();
    m_rtcp = makeSocket();
    const auto mode = QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint;
    if (!m_rtp->bind(QHostAddress::AnyIPv4, port, mode) || !m_rtcp->bind(QHostAddress::AnyIPv4, quint16(port + 1), mode)) {
        if (error)
            *error = QStringLiteral("cannot bind port %1: %2").arg(port).arg(m_rtp->errorString());
        stop();
        return false;
    }
    const bool ok = iface.isValid() ? m_rtp->joinMulticastGroup(group, iface) : m_rtp->joinMulticastGroup(group);
    if (!ok) {
        if (error)
            *error = QStringLiteral("cannot join %1: %2").arg(group.toString(), m_rtp->errorString());
        stop();
        return false;
    }
    // RTCP goes to the same group, one port up (spec 3.5.15).
    if (iface.isValid())
        m_rtcp->joinMulticastGroup(group, iface);
    else
        m_rtcp->joinMulticastGroup(group);
    m_group = group;
    m_iface = iface;

    m_rtp->setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, m_receiveBufferSize);
    const int granted = m_rtp->socketOption(QAbstractSocket::ReceiveBufferSizeSocketOption).toInt();
    qCDebug(lcRtp) << "joined" << group.toString() << "port" << port << "on" << iface.name() << "receive buffer" << granted;
    {
        QMutexLocker lock(&m_shared->mutex);
        m_shared->stats.receiveBufferSize = granted;
    }
    connect(m_rtp, &QUdpSocket::readyRead, this, &RtpReceiver::readRtp);
    connect(m_rtcp, &QUdpSocket::readyRead, this, &RtpReceiver::readRtcp);
    return true;
}

quint16 RtpReceiver::rtpPort() const
{
    return m_rtp ? m_rtp->localPort() : 0;
}

void RtpReceiver::stop()
{
    m_check.stop();
    for (QUdpSocket *socket : {m_rtp, m_rtcp}) {
        if (!socket)
            continue;
        if (!m_group.isNull())
            m_iface.isValid() ? socket->leaveMulticastGroup(m_group, m_iface) : socket->leaveMulticastGroup(m_group);
        socket->disconnect(this);
        socket->close();
        socket->deleteLater();
    }
    m_rtp = nullptr;
    m_rtcp = nullptr;
    m_group.clear();
    m_iface = {};
    if (m_alive) {
        m_alive = false;
        publish();
        emit aliveChanged(false);
    }
}

void RtpReceiver::start()
{
    m_lastPacket.invalidate();
    m_check.start();
}

void RtpReceiver::resetSequence()
{
    m_reorder.flush();
    m_reorder.reset();
}

void RtpReceiver::handleRtp(const char *data, qsizetype size)
{
    const auto header = RtpHeader::parse(data, size);
    if (!header || header->payloadType != 33) {
        qCDebug(lcRtp) << "dropping a datagram that is not RTP/MP2T, size" << size;
        return;
    }
    m_lastPacket.start();
    m_reorder.push(header->sequence, data + header->payloadOffset, header->payloadSize);
    if (!m_alive) {
        m_alive = true;
        publish();
        emit aliveChanged(true);
    }
}

void RtpReceiver::readRtp()
{
    while (m_rtp && m_rtp->hasPendingDatagrams()) {
        const qint64 n = m_rtp->readDatagram(m_datagram.data(), m_datagram.size());
        if (n > 0)
            handleRtp(m_datagram.constData(), n);
    }
    publish();
}

void RtpReceiver::handleRtcp(const QByteArray &data)
{
    ++m_rtcpPackets;
    if (const auto status = parseRtcpSignalStatus(data))
        emit signalStatus(*status);
}

void RtpReceiver::readRtcp()
{
    while (m_rtcp && m_rtcp->hasPendingDatagrams()) {
        const qint64 n = m_rtcp->readDatagram(m_datagram.data(), m_datagram.size());
        if (n > 0)
            handleRtcp(QByteArray(m_datagram.constData(), n));
    }
    publish();
}

void RtpReceiver::publish()
{
    QMutexLocker lock(&m_shared->mutex);
    m_shared->stats.bytes = m_bytes;
    m_shared->stats.rtp = m_reorder.counters();
    m_shared->stats.rtcpPackets = m_rtcpPackets;
    m_shared->stats.alive = m_alive;
}

void RtpReceiver::checkAlive()
{
    if (!m_lastPacket.isValid())
        return;
    const qint64 idle = m_lastPacket.elapsed();
    if (idle >= FlushHolesAfterMs) {
        // Do not hold data back waiting for packets that are not coming.
        m_reorder.flush();
        publish();
    }
    if (m_alive && idle >= m_deadAfterMs) {
        qCInfo(lcRtp) << "no RTP for" << idle << "ms";
        m_alive = false;
        publish();
        emit aliveChanged(false);
    }
}

}
