// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/stream.h>

#include "rtspclient.h"
#include "streamengine.h"
#include "streamshared.h"

#include <QThread>

namespace satip {

Stream::Stream(const Options &options, QObject *parent)
    : QObject(parent), m_options(options), m_shared(std::make_shared<StreamShared>(options.bufferSize))
{
    m_shared->buffer.setDataCallback([this] {
        QMetaObject::invokeMethod(this, [this] { emit readyRead(); }, Qt::QueuedConnection);
    });

    m_thread = new QThread;
    m_thread->setObjectName(QStringLiteral("satip-stream"));
    m_engine = createStreamEngine(options, m_shared);
    m_engine->moveToThread(m_thread);

    connect(m_engine, &StreamEngine::stateChanged, this, &Stream::setState);
    connect(m_engine, &StreamEngine::errorOccurred, this, [this](const Error &e) {
        m_error = e;
        emit errorOccurred(e);
    });
    connect(m_engine, &StreamEngine::signalStatus, this, [this](const SignalStatus &s) {
        m_signal = s;
        emit signalStatusChanged(s);
    });
    connect(m_engine, &StreamEngine::aliveChanged, this, &Stream::aliveChanged);
    connect(m_engine, &StreamEngine::retuned, this, &Stream::retuned);
    connect(m_engine, &StreamEngine::sessionChanged, this,
            [this](int streamId, const QByteArray &session, const QString &transport) {
                m_streamId = streamId >= 0 ? std::optional<int>(streamId) : std::nullopt;
                m_sessionId = session;
                m_transportText = transport;
                emit sessionChanged();
            });
    m_thread->start();
}

Stream::~Stream()
{
    StreamEngine *engine = m_engine;
    QMetaObject::invokeMethod(engine, [engine] {
        engine->shutdown(1000);
        delete engine;
        QThread::currentThread()->quit();
    }, Qt::QueuedConnection);
    m_thread->wait();
    delete m_thread;
}

void Stream::endSession(const Options &options, int streamId, const QByteArray &sessionId, QObject *parent,
                        std::function<void()> done)
{
    auto *client = new RtspClient(options.host, options.rtspPort, options.requestTimeoutMs, parent);
    RtspRequest r;
    r.method = "TEARDOWN";
    r.uri = rtspUri(options.host, options.rtspPort, streamId);
    r.headers.add("Session", sessionId);
    client->send(r, [client, done = std::move(done)](const RtspResponse &, const Error &) {
        client->deleteLater();
        if (done)
            done();
    });
}

void Stream::setState(State state)
{
    if (state == m_state)
        return;
    m_state = state;
    if (state == State::Idle || state == State::Failed) {
        m_streamId.reset();
        m_sessionId.clear();
    }
    emit stateChanged(state);
}

void Stream::open(const TuneRequest &request)
{
    m_error = {};
    m_signal.reset();
    m_shared->buffer.clear();
    QMetaObject::invokeMethod(m_engine, [engine = m_engine, request] { engine->open(request); }, Qt::QueuedConnection);
}

void Stream::retune(const TuneRequest &request)
{
    QMetaObject::invokeMethod(m_engine, [engine = m_engine, request] { engine->retune(request); }, Qt::QueuedConnection);
}

void Stream::close()
{
    QMetaObject::invokeMethod(m_engine, [engine = m_engine] { engine->close(); }, Qt::QueuedConnection);
}

StreamStatistics Stream::statistics() const
{
    StreamStatistics s;
    {
        QMutexLocker lock(&m_shared->mutex);
        s = m_shared->stats;
    }
    s.bytesDropped = m_shared->buffer.bytesDropped();
    return s;
}

qint64 Stream::read(char *data, qint64 maxSize)
{
    return m_shared->buffer.read(data, maxSize);
}

QByteArray Stream::readAll()
{
    return m_shared->buffer.readAll();
}

qint64 Stream::bytesAvailable() const
{
    return m_shared->buffer.bytesAvailable();
}

TsBuffer *Stream::buffer() const
{
    return &m_shared->buffer;
}

std::shared_ptr<TsBuffer> Stream::bufferHandle() const
{
    return std::shared_ptr<TsBuffer>(m_shared, &m_shared->buffer);
}

}
