// SPDX-License-Identifier: GPL-3.0-or-later
#include "logging.h"
#include "streamengine.h"
#include "streamshared.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrl>

namespace satip {

namespace {

// After a stream closes, SatPI takes a moment to free the tuner and answers
// 503 meanwhile; a retune hits that every time.
constexpr int BusyRetries = 5;
constexpr int BusyRetryDelayMs = 700;

}

HttpEngine::HttpEngine(const Stream::Options &options, std::shared_ptr<StreamShared> shared)
    : StreamEngine(options, std::move(shared))
{
    m_check.setInterval(100);
    connect(&m_check, &QTimer::timeout, this, &HttpEngine::checkAlive);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, [this] { start(m_attempt + 1); });
}

HttpEngine::~HttpEngine()
{
    stopReply();
}

void HttpEngine::open(const TuneRequest &request)
{
    if (m_state == Stream::State::Opening || m_state == Stream::State::Playing || m_state == Stream::State::Closing) {
        qCWarning(lcHttp) << "open() on a stream that is not idle";
        return;
    }
    if (!m_nam)
        m_nam = new QNetworkAccessManager(this);
    m_request = request;
    m_retuning = false;
    setState(Stream::State::Opening);
    start(0);
}

void HttpEngine::retune(const TuneRequest &request)
{
    if (m_state != Stream::State::Playing && m_state != Stream::State::Opening)
        return;
    m_request = request;
    m_retuning = m_state == Stream::State::Playing;
    stopReply();
    start(0);
}

void HttpEngine::start(int attempt)
{
    m_attempt = attempt;
    m_started = false;
    m_synced = false;
    m_pending.clear();
    QUrl url;
    url.setScheme(QStringLiteral("http"));
    url.setHost(m_options.host);
    url.setPort(m_options.httpPort);
    url.setPath(QStringLiteral("/"));
    url.setQuery(m_request.toQuery(), QUrl::StrictMode);

    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setTransferTimeout(0);
    qCDebug(lcHttp) << "GET" << url.toString();

    m_reply = m_nam->get(request);
    const quint64 generation = ++m_generation;
    connect(m_reply, &QNetworkReply::metaDataChanged, this, [this, generation] {
        if (generation == m_generation)
            onMetaData();
    });
    connect(m_reply, &QNetworkReply::readyRead, this, [this, generation] {
        if (generation == m_generation)
            onReadyRead();
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, generation] {
        if (generation == m_generation)
            onFinished();
    });
    // No reply at all: give up after the request timeout.
    QTimer::singleShot(m_options.requestTimeoutMs, this, [this, generation] {
        if (generation != m_generation || m_started || !m_reply)
            return;
        stopReply();
        Error e = makeError(Error::Kind::Timeout, QStringLiteral("no reply from %1").arg(m_options.host));
        emit errorOccurred(e);
        setState(Stream::State::Failed);
    });
}

void HttpEngine::onMetaData()
{
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 200 || m_started)
        return;
    m_started = true;
    const QString type = m_reply->header(QNetworkRequest::ContentTypeHeader).toString();
    if (!type.isEmpty() && type.compare(u"video/MP2T", Qt::CaseInsensitive) != 0)
        qCDebug(lcHttp) << "unexpected content type" << type;
    m_lastData.start();
    m_check.start();
    emit sessionChanged(-1, {}, QStringLiteral("HTTP ") + m_reply->url().toString());
    if (m_retuning) {
        m_retuning = false;
        emit retuned();
    }
    setState(Stream::State::Playing);
}

void HttpEngine::onReadyRead()
{
    if (!m_started) {
        onMetaData();
        if (!m_started)
            return; // an error body; read in onFinished
    }
    m_pending += m_reply->readAll();
    if (!m_synced) {
        // Start at a packet boundary.
        const qsizetype sync = m_pending.indexOf(char(0x47));
        if (sync < 0) {
            m_pending.clear();
            return;
        }
        m_pending.remove(0, sync);
        m_synced = true;
    }
    // Whole packets only, so a reply cut off mid-packet leaves no half packet behind.
    const qsizetype whole = m_pending.size() / TsBuffer::TsPacketSize * TsBuffer::TsPacketSize;
    if (whole == 0)
        return;
    m_shared->buffer.write(m_pending.constData(), whole);
    m_pending.remove(0, whole);
    m_bytes += quint64(whole);
    m_lastData.start();
    setAlive(true);
    QMutexLocker lock(&m_shared->mutex);
    m_shared->stats.bytes = m_bytes;
}

void HttpEngine::onFinished()
{
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

    if (m_state == Stream::State::Closing) {
        setAlive(false);
        setState(Stream::State::Idle);
        return;
    }

    Error error;
    if (status >= 300) {
        const QByteArray body = reply->isOpen() ? reply->readAll() : QByteArray();
        error = Error::fromStatus(status, reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString(), body);
        if (status == 503 && m_attempt < BusyRetries) {
            qCDebug(lcHttp) << "server busy, trying again";
            m_retry.start(BusyRetryDelayMs);
            return;
        }
    } else if (reply->error() != QNetworkReply::NoError) {
        error = makeError(Error::Kind::Network, reply->errorString());
    } else {
        error = makeError(Error::Kind::Network, QStringLiteral("the server ended the stream"));
    }

    m_check.stop();
    setAlive(false);
    if (m_retuning && m_state == Stream::State::Playing) {
        // Unlike RTSP, the old stream is gone already.
        m_retuning = false;
    }
    qCWarning(lcHttp) << error.message;
    emit errorOccurred(error);
    setState(Stream::State::Failed);
}

void HttpEngine::stopReply()
{
    ++m_generation;
    m_retry.stop();
    if (m_reply) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void HttpEngine::close()
{
    if (m_state == Stream::State::Idle || m_state == Stream::State::Closing)
        return;
    m_check.stop();
    stopReply();
    setState(Stream::State::Idle);
    setAlive(false);
}

void HttpEngine::checkAlive()
{
    if (m_alive && m_lastData.isValid() && m_lastData.elapsed() >= m_options.deadAfterMs) {
        qCInfo(lcHttp) << "no data for" << m_lastData.elapsed() << "ms";
        setAlive(false);
    }
}

void HttpEngine::setAlive(bool alive)
{
    if (alive == m_alive)
        return;
    m_alive = alive;
    {
        QMutexLocker lock(&m_shared->mutex);
        m_shared->stats.alive = alive;
    }
    emit aliveChanged(alive);
}

}
