// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/rtsp.h>
#include <satip/stream.h>

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

namespace satip {

class RtpReceiver;
class RtspClient;
struct StreamShared;

// The part of a Stream that runs in the stream thread.
class StreamEngine : public QObject
{
    Q_OBJECT

public:
    StreamEngine(const Stream::Options &options, std::shared_ptr<StreamShared> shared);

    virtual void open(const TuneRequest &request) = 0;
    virtual void retune(const TuneRequest &request) = 0;
    // Ends in Idle, after a TEARDOWN where there is a session.
    virtual void close() = 0;
    // close(), then wait for it up to timeoutMs.
    void shutdown(int timeoutMs);

    Stream::State state() const { return m_state; }

signals:
    void stateChanged(satip::Stream::State state);
    void errorOccurred(const satip::Error &error);
    void signalStatus(const satip::SignalStatus &status);
    void aliveChanged(bool alive);
    void retuned();
    void sessionChanged(int streamId, const QByteArray &session, const QString &transport);

protected:
    void setState(Stream::State state);
    static Error makeError(Error::Kind kind, const QString &message);

    Stream::Options m_options;
    std::shared_ptr<StreamShared> m_shared;
    Stream::State m_state = Stream::State::Idle;
};

StreamEngine *createStreamEngine(const Stream::Options &options, std::shared_ptr<StreamShared> shared);

// SETUP and PLAY over RTSP, data by RTP.
class RtspEngine : public StreamEngine
{
    Q_OBJECT

public:
    RtspEngine(const Stream::Options &options, std::shared_ptr<StreamShared> shared);

    void open(const TuneRequest &request) override;
    void retune(const TuneRequest &request) override;
    void close() override;

private:
    void setup();
    void onSetupReply(const RtspResponse &response, const Error &error);
    void play();
    void sendRetune(const TuneRequest &request);
    void sendKeepAlive();
    void sendWithSession(RtspRequest request, std::function<void(const RtspResponse &, const Error &)> callback);
    void setupAgain();
    void teardown(bool waitForReply);
    void cleanup();
    void fail(const Error &error);
    QByteArray streamUri(const QString &query = {}) const;

    RtspClient *m_rtsp = nullptr;
    RtpReceiver *m_receiver = nullptr;
    TuneRequest m_request;
    std::optional<TuneRequest> m_pendingRetune;
    bool m_retuning = false;
    bool m_closeRequested = false;
    QByteArray m_session;
    int m_timeout = 60;
    int m_streamId = -1;
    QString m_transportText;
    QTimer m_keepAlive{this};
    int m_keepAliveFailures = 0;
    int m_setupAttempts = 0;
    quint64 m_generation = 0; // bumps on cleanup, so stale callbacks do nothing
};

// GET http://host/?query (spec 3.5.16). A retune is a new request.
class HttpEngine : public StreamEngine
{
    Q_OBJECT

public:
    HttpEngine(const Stream::Options &options, std::shared_ptr<StreamShared> shared);
    ~HttpEngine() override;

    void open(const TuneRequest &request) override;
    void retune(const TuneRequest &request) override;
    void close() override;

private:
    void start(int attempt);
    void onMetaData();
    void onReadyRead();
    void onFinished();
    void stopReply();
    void checkAlive();
    void setAlive(bool alive);

    QNetworkAccessManager *m_nam = nullptr;
    QPointer<QNetworkReply> m_reply;
    TuneRequest m_request;
    bool m_retuning = false;
    bool m_started = false; // the current reply answered 200
    bool m_synced = false;
    QByteArray m_pending; // the start of a TS packet whose rest has not come yet
    quint64 m_bytes = 0;
    QElapsedTimer m_lastData;
    bool m_alive = false;
    QTimer m_check{this};
    QTimer m_retry{this};
    int m_attempt = 0;
    quint64 m_generation = 0;
};

// Joins a multicast group without any RTSP (rtp:// entries of M3U lists).
class MulticastEngine : public StreamEngine
{
    Q_OBJECT

public:
    MulticastEngine(const Stream::Options &options, std::shared_ptr<StreamShared> shared);

    void open(const TuneRequest &request) override;
    void retune(const TuneRequest &request) override;
    void close() override;

private:
    RtpReceiver *m_receiver = nullptr;
};

}
