// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "streamengine.h"

#include "logging.h"
#include "netutil.h"
#include "rtpreceiver.h"
#include "rtspclient.h"
#include "streamshared.h"

#include <QEventLoop>

namespace satip {

StreamEngine::StreamEngine(const Stream::Options &options, std::shared_ptr<StreamShared> shared)
    : m_options(options), m_shared(std::move(shared))
{
}

void StreamEngine::setState(Stream::State state)
{
    if (state == m_state)
        return;
    m_state = state;
    emit stateChanged(state);
}

Error StreamEngine::makeError(Error::Kind kind, const QString &message)
{
    Error e;
    e.kind = kind;
    e.message = message;
    return e;
}

void StreamEngine::shutdown(int timeoutMs)
{
    if (m_state == Stream::State::Idle || m_state == Stream::State::Failed)
        return;
    QEventLoop loop;
    connect(this, &StreamEngine::stateChanged, &loop, [&loop](Stream::State s) {
        if (s == Stream::State::Idle || s == Stream::State::Failed)
            loop.quit();
    });
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    close();
    if (m_state != Stream::State::Idle && m_state != Stream::State::Failed)
        loop.exec();
}

StreamEngine *createStreamEngine(const Stream::Options &options, std::shared_ptr<StreamShared> shared)
{
    switch (options.transport) {
    case Stream::Transport::RtpUnicast:
    case Stream::Transport::RtpMulticast:
    case Stream::Transport::RtpTcp:
        return new RtspEngine(options, std::move(shared));
    case Stream::Transport::Http:
        return new HttpEngine(options, std::move(shared));
    case Stream::Transport::MulticastReceive:
        return new MulticastEngine(options, std::move(shared));
    }
    return nullptr;
}

RtspEngine::RtspEngine(const Stream::Options &options, std::shared_ptr<StreamShared> shared)
    : StreamEngine(options, std::move(shared))
{
    m_keepAlive.setSingleShot(true);
    connect(&m_keepAlive, &QTimer::timeout, this, &RtspEngine::sendKeepAlive);
}

QByteArray RtspEngine::streamUri(const QString &query) const
{
    return rtspUri(m_options.host, m_options.rtspPort, m_streamId, query);
}

void RtspEngine::open(const TuneRequest &request)
{
    if (m_state == Stream::State::Opening || m_state == Stream::State::Playing || m_state == Stream::State::Closing) {
        qCWarning(lcRtsp) << "open() on a stream that is not idle";
        return;
    }
    m_request = request;
    m_pendingRetune.reset();
    m_closeRequested = false;
    m_keepAliveFailures = 0;
    m_setupAttempts = 0;
    setState(Stream::State::Opening);

    if (!m_rtsp) {
        m_rtsp = new RtspClient(m_options.host, m_options.rtspPort, m_options.requestTimeoutMs, this);
        if (m_options.transport == Stream::Transport::RtpTcp) {
            connect(m_rtsp, &RtspClient::interleavedFrame, this, [this](quint8 channel, const QByteArray &data) {
                if (!m_receiver || m_session.isEmpty())
                    return;
                if (channel == 0)
                    m_receiver->handleRtp(data.constData(), data.size());
                else if (channel == 1)
                    m_receiver->handleRtcp(data);
                m_receiver->publish();
            });
            connect(m_rtsp, &RtspClient::connectionClosed, this, [this] {
                // The data came on that connection.
                if (m_state == Stream::State::Playing)
                    fail(makeError(Error::Kind::Network, QStringLiteral("the server closed the RTSP connection")));
            });
        }
    }
    if (!m_receiver) {
        m_receiver = new RtpReceiver(m_shared, m_options.deadAfterMs, m_options.receiveBufferSize, this);
        connect(m_receiver, &RtpReceiver::signalStatus, this, &StreamEngine::signalStatus);
        connect(m_receiver, &RtpReceiver::aliveChanged, this, &StreamEngine::aliveChanged);
    }
    m_receiver->resetSequence();

    if (m_options.transport == Stream::Transport::RtpUnicast) {
        QString error;
        if (!m_receiver->bindUnicast(m_options.clientPort, &error)) {
            fail(makeError(Error::Kind::Network, error));
            return;
        }
    }
    setup();
}

void RtspEngine::setup()
{
    RtspRequest r;
    r.method = "SETUP";
    r.uri = m_options.joinStreamId ? rtspUri(m_options.host, m_options.rtspPort, *m_options.joinStreamId)
                                   : rtspUri(m_options.host, m_options.rtspPort, std::nullopt, m_request.toQuery());
    Transport t;
    switch (m_options.transport) {
    case Stream::Transport::RtpMulticast:
        t.mode = Transport::Mode::Multicast;
        if (!m_options.multicastGroup.isNull())
            t.destination = m_options.multicastGroup;
        if (m_options.multicastPort)
            t.port = PortPair(m_options.multicastPort, quint16(m_options.multicastPort + 1));
        t.ttl = m_options.multicastTtl;
        break;
    case Stream::Transport::RtpTcp:
        t.profile = "RTP/AVP/TCP";
        t.interleaved = PortPair(0, 1);
        break;
    default: {
        t.mode = Transport::Mode::Unicast;
        const quint16 port = m_receiver->rtpPort();
        t.clientPort = PortPair(port, quint16(port + 1));
        break;
    }
    }
    r.headers.add("Transport", t.toString());

    const quint64 generation = m_generation;
    m_rtsp->send(r, [this, generation](const RtspResponse &response, const Error &error) {
        if (generation == m_generation)
            onSetupReply(response, error);
    });
}

void RtspEngine::onSetupReply(const RtspResponse &response, const Error &error)
{
    if (error.isError()) {
        if (m_closeRequested) {
            cleanup();
            setState(Stream::State::Idle);
            return;
        }
        if (error.kind == Error::Kind::ServiceUnavailable && m_setupAttempts < m_options.busyRetries) {
            ++m_setupAttempts;
            qCDebug(lcRtsp) << "server busy, SETUP again in" << m_options.busyRetryDelayMs << "ms";
            const quint64 generation = m_generation;
            QTimer::singleShot(m_options.busyRetryDelayMs, this, [this, generation] {
                if (generation == m_generation && !m_closeRequested)
                    setup();
                else if (generation == m_generation) {
                    cleanup();
                    setState(Stream::State::Idle);
                }
            });
            return;
        }
        Error e = error;
        e.message = QStringLiteral("SETUP failed: %1").arg(error.message);
        fail(e);
        return;
    }
    const auto session = response.session();
    if (!session || session->id.isEmpty()) {
        fail(makeError(Error::Kind::Protocol, QStringLiteral("SETUP reply without a session")));
        return;
    }
    m_session = session->id;
    // 0 means the session never expires (usual for multicast, spec 3.5.2).
    m_timeout = session->timeout == 0 ? 0 : std::max(session->timeout, 2);

    if (m_closeRequested) {
        teardown(true);
        return;
    }

    const auto streamId = response.streamId();
    if (streamId)
        m_streamId = *streamId;
    else if (m_options.joinStreamId)
        m_streamId = *m_options.joinStreamId;
    else {
        teardown(false);
        fail(makeError(Error::Kind::Protocol, QStringLiteral("SETUP reply without com.ses.streamID")));
        return;
    }

    const auto transport = response.transport();
    m_transportText = transport ? QString::fromLatin1(transport->toString()) : QString();
    if (m_options.transport == Stream::Transport::RtpUnicast && transport && transport->clientPort
        && transport->clientPort->first != m_receiver->rtpPort())
        qCWarning(lcRtsp) << "server sends to port" << transport->clientPort->first << "but we listen on"
                          << m_receiver->rtpPort();

    if (m_options.transport == Stream::Transport::RtpTcp && (!transport || !transport->interleaved)) {
        // Some servers, SatPI among them, answer with a UDP transport instead.
        teardown(false);
        fail(makeError(Error::Kind::Protocol, QStringLiteral("the server does not offer RTP over TCP (it answered %1)")
                                                  .arg(m_transportText)));
        return;
    }

    if (m_options.transport == Stream::Transport::RtpMulticast) {
        const QHostAddress group = transport && !transport->destination.isNull() ? transport->destination
                                                                                 : m_options.multicastGroup;
        const quint16 port = transport && transport->port ? transport->port->first : m_options.multicastPort;
        if (group.isNull() || !group.isMulticast() || port == 0) {
            teardown(false);
            // SatPI answers destination=0.0.0.0;port=0-0 unless the client names them.
            fail(makeError(Error::Kind::Protocol,
                           QStringLiteral("the server picked no multicast group and port (it answered %1)").arg(m_transportText)));
            return;
        }
        QString joinError;
        if (!m_receiver->joinMulticast(group, port, multicastInterface(m_options), &joinError)) {
            teardown(false);
            fail(makeError(Error::Kind::Network, joinError));
            return;
        }
    }

    qCDebug(lcRtsp) << "session" << m_session << "timeout" << m_timeout << "stream" << m_streamId << m_transportText;
    emit sessionChanged(m_streamId, m_session, m_transportText);
    play();
}

void RtspEngine::play()
{
    RtspRequest r;
    r.method = "PLAY";
    r.uri = streamUri();
    const quint64 generation = m_generation;
    sendWithSession(r, [this, generation](const RtspResponse &, const Error &error) {
        if (generation != m_generation)
            return;
        if (m_closeRequested) {
            teardown(true);
            return;
        }
        if (error.isError()) {
            Error e = error;
            e.message = QStringLiteral("PLAY failed: %1").arg(error.message);
            teardown(false);
            fail(e);
            return;
        }
        m_receiver->start();
        setState(Stream::State::Playing);
        if (m_pendingRetune) {
            const TuneRequest next = *m_pendingRetune;
            m_pendingRetune.reset();
            sendRetune(next);
        }
    });
}

void RtspEngine::retune(const TuneRequest &request)
{
    if (m_options.joinStreamId) {
        emit errorOccurred(makeError(Error::Kind::Forbidden, QStringLiteral("a joined stream cannot be retuned")));
        return;
    }
    if (m_state == Stream::State::Opening) {
        m_request = request;
        m_pendingRetune = request;
        return;
    }
    if (m_state != Stream::State::Playing)
        return;
    if (m_retuning) {
        m_pendingRetune = request;
        return;
    }
    sendRetune(request);
}

void RtspEngine::sendRetune(const TuneRequest &request)
{
    m_request = request;
    m_retuning = true;
    RtspRequest r;
    r.method = "PLAY";
    r.uri = streamUri(request.toQuery());
    const quint64 generation = m_generation;
    sendWithSession(r, [this, generation](const RtspResponse &, const Error &error) {
        if (generation != m_generation)
            return;
        m_retuning = false;
        if (error.kind == Error::Kind::SessionNotFound) {
            setupAgain();
            return;
        }
        if (error.isError()) {
            // The old tuning keeps playing.
            Error e = error;
            e.message = QStringLiteral("retune failed: %1").arg(error.message);
            emit errorOccurred(e);
        } else {
            emit retuned();
        }
        if (m_pendingRetune && m_state == Stream::State::Playing) {
            const TuneRequest next = *m_pendingRetune;
            m_pendingRetune.reset();
            sendRetune(next);
        }
    });
}

void RtspEngine::sendWithSession(RtspRequest request, std::function<void(const RtspResponse &, const Error &)> callback)
{
    request.headers.add("Session", m_session);
    m_rtsp->send(request, std::move(callback));
    // Any request with the session keeps it alive (spec 3.5.4).
    if (m_timeout > 0)
        m_keepAlive.start(m_timeout * 800);
}

void RtspEngine::sendKeepAlive()
{
    if (m_state != Stream::State::Playing || m_session.isEmpty())
        return;
    if (m_rtsp->isBusy()) {
        m_keepAlive.start(1000);
        return;
    }
    RtspRequest r;
    r.method = "OPTIONS";
    r.uri = rtspUri(m_options.host, m_options.rtspPort);
    const quint64 generation = m_generation;
    sendWithSession(r, [this, generation](const RtspResponse &, const Error &error) {
        if (generation != m_generation)
            return;
        if (!error.isError()) {
            m_keepAliveFailures = 0;
            return;
        }
        if (error.kind == Error::Kind::SessionNotFound) {
            qCInfo(lcRtsp) << "session expired on the server, setting up again";
            setupAgain();
            return;
        }
        if (++m_keepAliveFailures >= 3) {
            Error e = error;
            e.message = QStringLiteral("keep-alive failed: %1").arg(error.message);
            fail(e);
            return;
        }
        qCWarning(lcRtsp) << "keep-alive failed:" << error.message;
        m_keepAlive.start(2000);
    });
}

void RtspEngine::setupAgain()
{
    m_keepAlive.stop();
    m_session.clear();
    m_streamId = -1;
    m_retuning = false;
    if (m_pendingRetune) {
        m_request = *m_pendingRetune;
        m_pendingRetune.reset();
    }
    m_receiver->resetSequence();
    m_setupAttempts = 0;
    setState(Stream::State::Opening);
    setup();
}

void RtspEngine::teardown(bool waitForReply)
{
    m_keepAlive.stop();
    if (waitForReply && !m_session.isEmpty())
        setState(Stream::State::Closing);
    if (m_receiver)
        m_receiver->stop();
    if (m_session.isEmpty()) {
        if (waitForReply) {
            cleanup();
            setState(Stream::State::Idle);
        }
        return;
    }
    RtspRequest r;
    r.method = "TEARDOWN";
    r.uri = streamUri();
    r.headers.add("Session", m_session);
    m_session.clear();
    m_rtsp->abort();
    if (!waitForReply) {
        m_rtsp->send(r, nullptr);
        return;
    }
    const quint64 generation = m_generation;
    m_rtsp->send(r, [this, generation](const RtspResponse &, const Error &error) {
        if (generation != m_generation)
            return;
        if (error.isError())
            qCDebug(lcRtsp) << "TEARDOWN:" << error.message;
        cleanup();
        setState(Stream::State::Idle);
    });
}

void RtspEngine::close()
{
    m_pendingRetune.reset();
    switch (m_state) {
    case Stream::State::Idle:
    case Stream::State::Closing:
        return;
    case Stream::State::Failed:
        cleanup();
        setState(Stream::State::Idle);
        return;
    case Stream::State::Opening:
        if (m_session.isEmpty() && m_rtsp && m_rtsp->isBusy()) {
            // SETUP is out; tear down once we know the session.
            m_closeRequested = true;
            setState(Stream::State::Closing);
            return;
        }
        break;
    case Stream::State::Playing:
        break;
    }
    teardown(true);
}

void RtspEngine::cleanup()
{
    ++m_generation;
    m_keepAlive.stop();
    if (m_receiver)
        m_receiver->stop();
    if (m_rtsp) {
        // A TEARDOWN sent without waiting may still be on its way out.
        if (!m_rtsp->isBusy()) {
            m_rtsp->abort();
            m_rtsp->closeConnection();
        }
    }
    m_session.clear();
    m_streamId = -1;
    m_retuning = false;
    m_closeRequested = false;
    m_pendingRetune.reset();
}

void RtspEngine::fail(const Error &error)
{
    qCWarning(lcRtsp) << error.message;
    cleanup();
    emit errorOccurred(error);
    setState(Stream::State::Failed);
}

}
