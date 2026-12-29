// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "rtspclient.h"

#include "logging.h"

#include <QTcpSocket>

namespace satip {

RtspClient::RtspClient(const QString &host, quint16 port, int timeoutMs, QObject *parent)
    : QObject(parent), m_host(host), m_port(port), m_timeoutMs(timeoutMs)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        if (!m_current)
            return;
        qCWarning(lcRtsp) << m_current->request.method << "timed out";
        Error e;
        e.kind = Error::Kind::Timeout;
        e.message = QStringLiteral("no reply to %1 from %2").arg(QString::fromLatin1(m_current->request.method), m_host);
        // A late reply would not match anything, so start over.
        dropSocket();
        finish({}, e);
    });
}

RtspClient::~RtspClient()
{
    if (m_socket)
        m_socket->disconnect(this);
}

bool RtspClient::isConnected() const
{
    return m_socket && m_socket->state() == QAbstractSocket::ConnectedState;
}

void RtspClient::send(const RtspRequest &request, Callback callback)
{
    m_queue.enqueue(Pending{request, std::move(callback)});
    sendNext();
}

void RtspClient::abort()
{
    m_queue.clear();
    m_current.reset();
    m_timer.stop();
}

void RtspClient::dropSocket()
{
    if (!m_socket)
        return;
    m_socket->disconnect(this);
    m_socket->abort();
    m_socket->deleteLater();
    m_socket = nullptr;
    m_socketUsed = false;
    m_parser.reset();
}

void RtspClient::sendNext()
{
    if (m_current || m_queue.isEmpty())
        return;
    m_current = m_queue.dequeue();
    m_current->cseq = ++m_cseq;
    writeCurrent();
}

void RtspClient::writeCurrent()
{
    qCDebug(lcRtsp) << m_current->request.method << "to" << m_host << m_port << (m_socket ? "" : "(connecting)");
    m_currentGotData = false;
    m_timer.start(m_timeoutMs);

    if (!m_socket) {
        m_socket = new QTcpSocket(this);
        m_socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        connect(m_socket, &QTcpSocket::readyRead, this, &RtspClient::onReadyRead);
        connect(m_socket, &QTcpSocket::disconnected, this, &RtspClient::onDisconnected);
        connect(m_socket, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError error) {
            if (error == QAbstractSocket::RemoteHostClosedError)
                return; // disconnected() follows
            onDisconnected();
        });
        connect(m_socket, &QTcpSocket::connected, this, [this] {
            if (m_current)
                m_socket->write(m_current->request.serialize(m_current->cseq));
        });
        m_socket->connectToHost(m_host, m_port);
        return;
    }
    m_socket->write(m_current->request.serialize(m_current->cseq));
}

void RtspClient::onReadyRead()
{
    m_parser.append(m_socket->readAll());
    if (m_current)
        m_currentGotData = true;
    for (;;) {
        switch (m_parser.next()) {
        case RtspResponseParser::Result::NeedMore:
            return;
        case RtspResponseParser::Result::Interleaved: {
            const InterleavedFrame frame = m_parser.takeFrame();
            emit interleavedFrame(frame.channel, frame.data);
            if (!m_socket)
                return; // a slot closed us
            break;
        }
        case RtspResponseParser::Result::Response: {
            const RtspResponse response = m_parser.takeResponse();
            m_socketUsed = true;
            if (!m_current) {
                qCDebug(lcRtsp) << "reply without a request, status" << response.status;
                break;
            }
            const auto cseq = response.cseq();
            if (cseq && *cseq != m_current->cseq) {
                qCDebug(lcRtsp) << "skipping reply for CSeq" << *cseq << "while waiting for" << m_current->cseq;
                m_currentGotData = false;
                break;
            }
            qCDebug(lcRtsp) << m_current->request.method << "->" << response.status << response.reason;
            finish(response, response.error());
            if (!m_socket)
                return;
            break;
        }
        case RtspResponseParser::Result::Error: {
            qCWarning(lcRtsp) << "bad data from server:" << m_parser.errorString();
            Error e;
            e.kind = Error::Kind::Protocol;
            e.message = m_parser.errorString();
            dropSocket();
            if (m_current)
                finish({}, e);
            return;
        }
        }
    }
}

void RtspClient::onDisconnected()
{
    if (!m_socket)
        return;
    const QString reason = m_socket->errorString();
    const bool reused = m_socketUsed;
    dropSocket();

    if (!m_current) {
        emit connectionClosed();
        return;
    }
    // The server closed an idle connection just as we used it: try once more.
    if (reused && !m_currentGotData && !m_current->retried) {
        qCDebug(lcRtsp) << "connection closed, sending" << m_current->request.method << "again";
        m_current->retried = true;
        writeCurrent();
        return;
    }
    Error e;
    e.kind = Error::Kind::Network;
    e.message = QStringLiteral("%1:%2: %3").arg(m_host).arg(m_port).arg(reason);
    finish({}, e);
}

void RtspClient::finish(const RtspResponse &response, const Error &error)
{
    m_timer.stop();
    Pending done = std::move(*m_current);
    m_current.reset();
    if (done.callback)
        done.callback(response, error);
    sendNext();
}

}
