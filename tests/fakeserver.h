// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QHash>
#include <QNetworkInterface>
#include <QObject>
#include <QPointer>
#include <QTcpServer>
#include <QTimer>
#include <QUdpSocket>

#include <functional>

class QTcpSocket;

// Answers M-SEARCH on a unicast port on 127.0.0.1.
class FakeSsdpResponder : public QObject
{
    Q_OBJECT

public:
    explicit FakeSsdpResponder(QObject *parent = nullptr);

    quint16 port() const { return m_socket.localPort(); }
    int searchesReceived() const { return m_searches; }

    QByteArray uuid = "53617450-495f-5365-7276-000000000001";
    QByteArray location;
    int bootId = 1;
    int maxAge = 1800;
    bool answer = true;

private:
    void read();

    QUdpSocket m_socket;
    int m_searches = 0;
};

// A tiny HTTP/1.0 server. Static files by path; a handler can take over a
// path prefix and write to the socket itself (for streaming).
class FakeHttpServer : public QObject
{
    Q_OBJECT

public:
    using Handler = std::function<void(QTcpSocket *socket, const QByteArray &target)>;

    explicit FakeHttpServer(QObject *parent = nullptr);

    quint16 port() const { return m_server.serverPort(); }
    QByteArray baseUrl() const;

    void setFile(const QByteArray &path, const QByteArray &body, const QByteArray &contentType = "text/xml",
                 int status = 200);
    void setHandler(const QByteArray &pathPrefix, Handler handler);
    int requests(const QByteArray &path) const { return m_requests.value(path); }

    static void writeResponse(QTcpSocket *socket, int status, const QByteArray &contentType,
                              const QByteArray &body, bool close = true);

private:
    struct File
    {
        QByteArray body;
        QByteArray contentType;
        int status = 200;
    };

    void onConnection();

    QTcpServer m_server;
    QHash<QByteArray, File> m_files;
    QList<QPair<QByteArray, Handler>> m_handlers;
    QHash<QByteArray, int> m_requests;
};

// TS packets on PID 0x100 that carry their own index, so a test can check
// order and loss after the trip through the client.
QByteArray makeTsPackets(quint32 firstIndex, int count);
QList<quint32> tsPacketIndexes(const QByteArray &ts, bool *aligned = nullptr);

// An RTCP compound packet (SR + APP "SES1") as SAT>IP servers send it.
QByteArray makeRtcpSes1(const QByteArray &text);

// A small SAT>IP RTSP server: SETUP, PLAY, OPTIONS, TEARDOWN, with RTP and
// RTCP sent from generated TS packets. Faults can be switched on per test.
class FakeRtspServer : public QObject
{
    Q_OBJECT

public:
    explicit FakeRtspServer(QObject *parent = nullptr);

    quint16 port() const { return m_server.serverPort(); }

    // Behaviour
    int sessionTimeout = 60;
    bool sendTimeout = true;      // put ";timeout=" in the Session header
    bool closeAfterReply = false; // like "Connection: close" servers
    int setupStatus = 200;
    QByteArray setupErrorBody;
    int busySetups = 0;           // answer this many SETUPs with 503 first
    int teardownDelayMs = 0;      // before the TEARDOWN is answered
    int playStatus = 200;         // for PLAY with a query (retune)
    bool answerOptionsWith454 = false;
    bool ignoreRequests = false;  // never reply
    bool sendData = true;
    int packetsPerTick = 4;       // RTP packets each dataIntervalMs
    int dataIntervalMs = 5;
    int rtcpIntervalMs = 200;
    int tsPerRtp = 7;
    // Faults in the RTP flow, by packet number since PLAY
    int dropEvery = 0;            // 0: none
    int swapEvery = 0;            // swap packet n and n+1
    int duplicateEvery = 0;
    int emptyEvery = 0;           // send an empty RTP packet instead of data
    bool offerTcp = true;         // false: answer a TCP SETUP with UDP, like SatPI
    bool pickMulticastGroup = true; // false: answer 0.0.0.0/0-0, like SatPI
    int multicastTimeout = 0;     // 0 is "never" (spec 3.5.2)
    QNetworkInterface multicastInterface;
    // Content for the current query instead of counter packets: count TS
    // packets, and the SES1 text of the RTCP APP packets.
    std::function<QByteArray(const QByteArray &query, int count)> tsSource;
    std::function<QByteArray(const QByteArray &query)> rtcpText;

    // What happened
    struct Request
    {
        QByteArray method;
        QByteArray uri;
        QByteArray session;
        QByteArray transport;
    };
    QList<Request> requests;
    int count(const QByteArray &method) const;
    QByteArray lastQuery() const { return m_query; }
    quint32 packetsSent() const { return m_tsIndex; }
    bool playing() const { return m_playing; }
    // macOS now and then refuses a multicast send ("Unable to send a datagram").
    int sendFailures = 0;
    // Forget the session, as if the server timed it out.
    void dropSession() { m_session.clear(); stopData(); }

private:
    void onConnection();
    void handle(QTcpSocket *socket, const QByteArray &request);
    void reply(QTcpSocket *socket, int status, int cseq, const QList<QByteArray> &headers = {},
               const QByteArray &body = {});
    void startData();
    void stopData();
    void tick();
    void sendRtp(const QByteArray &payload, quint16 seq);

    QTcpServer m_server;
    QUdpSocket m_udp;
    QUdpSocket m_udpRtcp;
    enum class Mode { Unicast, Multicast, Tcp };
    void sendRtcp(const QByteArray &packet);

    Mode m_mode = Mode::Unicast;
    QPointer<QTcpSocket> m_tcp; // interleaved data goes here
    QHostAddress m_client;
    quint16 m_clientPort = 0;
    QByteArray m_session;
    QByteArray m_query;
    int m_streamId = 0;
    bool m_playing = false;
    QTimer *m_dataTimer = nullptr;
    QTimer *m_rtcpTimer = nullptr;
    quint32 m_tsIndex = 0;
    quint32 m_rtpCount = 0;
    quint16 m_seq = 1000;
    QByteArray m_held; // the packet held back by swapEvery
    quint16 m_heldSeq = 0;
    bool m_hasHeld = false;
};
