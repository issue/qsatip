// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "logging.h"
#include "netutil.h"
#include "rtpreceiver.h"
#include "streamengine.h"

namespace satip {

MulticastEngine::MulticastEngine(const Stream::Options &options, std::shared_ptr<StreamShared> shared)
    : StreamEngine(options, std::move(shared))
{
}

void MulticastEngine::open(const TuneRequest &)
{
    if (m_state == Stream::State::Playing)
        return;
    if (!m_receiver) {
        m_receiver = new RtpReceiver(m_shared, m_options.deadAfterMs, m_options.receiveBufferSize, this);
        connect(m_receiver, &RtpReceiver::signalStatus, this, &StreamEngine::signalStatus);
        connect(m_receiver, &RtpReceiver::aliveChanged, this, &StreamEngine::aliveChanged);
    }
    setState(Stream::State::Opening);
    m_receiver->resetSequence();

    const QHostAddress &group = m_options.multicastGroup;
    if (!group.isMulticast() || m_options.multicastPort == 0) {
        emit errorOccurred(makeError(Error::Kind::Protocol, QStringLiteral("no multicast group and port given")));
        setState(Stream::State::Failed);
        return;
    }
    // The group is reached the way the server is, when we know the server.
    const QNetworkInterface iface = multicastInterface(m_options);
    QString error;
    if (!m_receiver->joinMulticast(group, m_options.multicastPort, iface, &error)) {
        qCWarning(lcRtp) << error;
        emit errorOccurred(makeError(Error::Kind::Network, error));
        setState(Stream::State::Failed);
        return;
    }
    m_receiver->start();
    emit sessionChanged(-1, {}, QStringLiteral("rtp://%1:%2").arg(group.toString()).arg(m_options.multicastPort));
    setState(Stream::State::Playing);
}

void MulticastEngine::retune(const TuneRequest &)
{
    emit errorOccurred(makeError(Error::Kind::Forbidden, QStringLiteral("a multicast group cannot be retuned")));
}

void MulticastEngine::close()
{
    setState(Stream::State::Idle);
    if (m_receiver)
        m_receiver->stop();
}

}
