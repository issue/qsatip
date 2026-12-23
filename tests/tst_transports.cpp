// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "fakeserver.h"

#include <satip/stream.h>

#include <QNetworkInterface>
#include <QSignalSpy>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QTest>
#include <QtEndian>

using namespace satip;

namespace {

TuneRequest tune(double freq)
{
    TuneRequest r;
    r.freq = freq;
    r.msys = DeliverySystem::DvbT2;
    r.bw = 8;
    r.pids = PidList::of({0, 16, 17});
    return r;
}

bool waitForState(Stream &stream, Stream::State state, int timeoutMs = 3000)
{
    QDeadlineTimer deadline(timeoutMs);
    while (stream.state() != state && !deadline.hasExpired())
        QTest::qWait(10);
    return stream.state() == state;
}

struct Sink
{
    explicit Sink(Stream &s)
    {
        QObject::connect(&s, &Stream::readyRead, &s, [this, &s] { data += s.readAll(); });
    }
    QByteArray data;
};

void verifyContinuous(const QByteArray &data)
{
    bool aligned = false;
    const QList<quint32> indexes = tsPacketIndexes(data, &aligned);
    QVERIFY(aligned);
    QVERIFY(!indexes.isEmpty());
    for (int i = 1; i < indexes.size(); ++i)
        QCOMPARE(indexes[i], indexes[i - 1] + 1);
}

// In order; whole RTP packets may be missing, at most maxLost of them.
void verifyInOrder(const QByteArray &data, int tsPerRtp, quint64 maxLost)
{
    bool aligned = false;
    const QList<quint32> indexes = tsPacketIndexes(data, &aligned);
    QVERIFY(aligned);
    QVERIFY(!indexes.isEmpty());
    quint64 lost = 0;
    for (int i = 1; i < indexes.size(); ++i) {
        QVERIFY(indexes[i] > indexes[i - 1]);
        const quint32 gap = indexes[i] - indexes[i - 1] - 1;
        QCOMPARE(gap % quint32(tsPerRtp), 0u);
        lost += gap / quint32(tsPerRtp);
    }
    QVERIFY(lost <= maxLost);
}

// An interface that can send multicast to itself, for the multicast tests.
// Some machines, such as CI virtual machines, do not deliver multicast to
// themselves; the multicast tests cannot run there.
bool multicastLoopsBack(const QNetworkInterface &iface)
{
    static int result = -1;
    if (result >= 0)
        return result == 1;
    const QHostAddress group(QStringLiteral("239.255.44.45"));
    QUdpSocket receiver;
    QUdpSocket sender;
    result = 0;
    if (!receiver.bind(QHostAddress::AnyIPv4, 0, QUdpSocket::ShareAddress)
        || !receiver.joinMulticastGroup(group, iface))
        return false;
    sender.setMulticastInterface(iface);
    sender.setSocketOption(QAbstractSocket::MulticastLoopbackOption, 1);
    for (int i = 0; i < 10 && result == 0; ++i) {
        sender.writeDatagram("probe", group, receiver.localPort());
        if (receiver.waitForReadyRead(200))
            result = 1;
    }
    if (result == 0)
        qInfo("multicast does not come back on %s", qPrintable(iface.name()));
    return result == 1;
}

QNetworkInterface multicastInterface()
{
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        const auto f = iface.flags();
        if (!f.testFlag(QNetworkInterface::IsUp) || !f.testFlag(QNetworkInterface::IsRunning)
            || !f.testFlag(QNetworkInterface::CanMulticast) || f.testFlag(QNetworkInterface::IsLoopBack)
            || f.testFlag(QNetworkInterface::IsPointToPoint))
            continue;
        for (const QNetworkAddressEntry &e : iface.addressEntries()) {
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol)
                return multicastLoopsBack(iface) ? iface : QNetworkInterface();
        }
    }
    return {};
}

// Streams generated TS over HTTP in chunks that do not line up with packets.
class FakeHttpStreamer : public QObject
{
public:
    explicit FakeHttpStreamer(FakeHttpServer &server)
    {
        server.setHandler("/", [this](QTcpSocket *socket, const QByteArray &target) {
            targets.append(target);
            if (busyReplies > 0) {
                --busyReplies;
                FakeHttpServer::writeResponse(socket, 503, "text/plain", "No-More: frontends");
                return;
            }
            if (status != 200) {
                FakeHttpServer::writeResponse(socket, status, "text/plain", "nope");
                return;
            }
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: video/MP2T\r\nConnection: close\r\n\r\n");
            auto *timer = new QTimer(socket);
            auto pending = std::make_shared<QByteArray>();
            auto sent = std::make_shared<int>(0);
            QObject::connect(timer, &QTimer::timeout, socket, [this, socket, pending, sent] {
                while (pending->size() < 1000) {
                    pending->append(makeTsPackets(m_index, 7));
                    m_index += 7;
                }
                socket->write(pending->left(1000));
                pending->remove(0, 1000);
                if (endAfterChunks && ++*sent >= endAfterChunks)
                    socket->disconnectFromHost();
            });
            timer->start(5);
            ++connections;
            QObject::connect(socket, &QObject::destroyed, this, [this] { ++closed; });
        });
    }

    QList<QByteArray> targets;
    int busyReplies = 0;
    int status = 200;
    int endAfterChunks = 0;
    int connections = 0;
    int closed = 0;

private:
    quint32 m_index = 0;
};

}

class TestTransports : public QObject
{
    Q_OBJECT

private:
    Stream::Options rtspOptions(const FakeRtspServer &server, Stream::Transport transport)
    {
        Stream::Options o;
        o.transport = transport;
        o.host = QStringLiteral("127.0.0.1");
        o.rtspPort = server.port();
        o.requestTimeoutMs = 1000;
        o.deadAfterMs = 500;
        return o;
    }

    Stream::Options httpOptions(const FakeHttpServer &server)
    {
        Stream::Options o;
        o.transport = Stream::Transport::Http;
        o.host = QStringLiteral("127.0.0.1");
        o.httpPort = server.port();
        o.requestTimeoutMs = 1000;
        o.deadAfterMs = 500;
        return o;
    }

private slots:
    void initTestCase()
    {
        qRegisterMetaType<satip::Error>();
        qRegisterMetaType<satip::SignalStatus>();
        qRegisterMetaType<satip::Stream::State>();
    }

    void tcpInterleaved()
    {
        FakeRtspServer server;
        Stream stream(rtspOptions(server, Stream::Transport::RtpTcp));
        Sink sink(stream);
        QSignalSpy signal(&stream, &Stream::signalStatusChanged);
        QSignalSpy retuned(&stream, &Stream::retuned);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QCOMPARE(server.requests[0].transport, "RTP/AVP/TCP;unicast;interleaved=0-1");
        QTRY_VERIFY(sink.data.size() > 188 * 7 * 100);
        QTRY_VERIFY(!signal.isEmpty());
        QCOMPARE(stream.signalStatus()->level, 200);

        // Requests go out on the connection that carries the data.
        stream.retune(tune(474));
        QVERIFY(retuned.wait(2000));
        QCOMPARE(server.lastQuery(), "freq=474&bw=8&msys=dvbt2&pids=0,16,17");

        stream.close();
        QVERIFY(waitForState(stream, Stream::State::Idle));
        QCOMPARE(server.count("TEARDOWN"), 1);
        sink.data += stream.readAll();
        verifyContinuous(sink.data);
        QCOMPARE(stream.statistics().rtp.lost, 0u);
    }

    void tcpNotOffered()
    {
        FakeRtspServer server;
        server.offerTcp = false;
        Stream stream(rtspOptions(server, Stream::Transport::RtpTcp));
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Failed));
        QCOMPARE(stream.lastError().kind, Error::Kind::Protocol);
        QVERIFY(stream.lastError().message.contains(u"TCP"));
        QTRY_COMPARE(server.count("TEARDOWN"), 1);
    }

    void tcpConnectionLost()
    {
        FakeRtspServer server;
        Stream stream(rtspOptions(server, Stream::Transport::RtpTcp));
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        server.closeAfterReply = true;
        stream.retune(tune(474)); // the reply closes the connection
        QVERIFY(waitForState(stream, Stream::State::Failed));
        QCOMPARE(stream.lastError().kind, Error::Kind::Network);
    }

    void multicastSetup()
    {
        const QNetworkInterface iface = multicastInterface();
        if (!iface.isValid())
            QSKIP("no interface that delivers multicast to this machine");
        FakeRtspServer server;
        server.multicastInterface = iface;
        Stream::Options o = rtspOptions(server, Stream::Transport::RtpMulticast);
        o.multicastInterface = iface.name();
        Stream stream(o);
        Sink sink(stream);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QCOMPARE(server.requests[0].transport, "RTP/AVP;multicast");
        QVERIFY(stream.transportDescription().contains(u"239.255.42.42"));
        QTRY_VERIFY(sink.data.size() > 188 * 7 * 50);
        QTRY_VERIFY(stream.signalStatus().has_value());
        // timeout=0: the session never expires, so no keep-alive.
        QTest::qWait(500);
        QCOMPARE(server.count("OPTIONS"), 0);
        stream.close();
        QVERIFY(waitForState(stream, Stream::State::Idle));
        QCOMPARE(server.count("TEARDOWN"), 1);
        sink.data += stream.readAll();
        verifyInOrder(sink.data, server.tsPerRtp, quint64(server.sendFailures));
        QVERIFY(stream.statistics().rtp.lost <= quint64(server.sendFailures));
    }

    void multicastGroupRequested()
    {
        const QNetworkInterface iface = multicastInterface();
        if (!iface.isValid())
            QSKIP("no interface that delivers multicast to this machine");
        FakeRtspServer server;
        server.multicastInterface = iface;
        server.pickMulticastGroup = false;
        Stream::Options o = rtspOptions(server, Stream::Transport::RtpMulticast);
        o.multicastInterface = iface.name();
        o.multicastGroup = QHostAddress(QStringLiteral("239.255.43.43"));
        o.multicastPort = 47100;
        o.multicastTtl = 1;
        Stream stream(o);
        Sink sink(stream);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QCOMPARE(server.requests[0].transport, "RTP/AVP;multicast;destination=239.255.43.43;port=47100-47101;ttl=1");
        QTRY_VERIFY(sink.data.size() > 188 * 7 * 50);
    }

    void multicastNoGroup()
    {
        FakeRtspServer server;
        server.pickMulticastGroup = false;
        Stream stream(rtspOptions(server, Stream::Transport::RtpMulticast));
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Failed));
        QCOMPARE(stream.lastError().kind, Error::Kind::Protocol);
        QVERIFY(stream.lastError().message.contains(u"0.0.0.0"));
        QTRY_COMPARE(server.count("TEARDOWN"), 1);
    }

    void multicastReceive()
    {
        const QNetworkInterface iface = multicastInterface();
        if (!iface.isValid())
            QSKIP("no interface that delivers multicast to this machine");
        const QHostAddress group(QStringLiteral("239.255.44.44"));
        const quint16 port = 47200;

        Stream::Options o;
        o.transport = Stream::Transport::MulticastReceive;
        o.multicastGroup = group;
        o.multicastPort = port;
        o.multicastInterface = iface.name();
        Stream stream(o);
        Sink sink(stream);
        QSignalSpy errors(&stream, &Stream::errorOccurred);
        stream.open({});
        QVERIFY(waitForState(stream, Stream::State::Playing));

        QUdpSocket sender;
        sender.bind(QHostAddress::AnyIPv4, 0);
        sender.setMulticastInterface(iface);
        sender.setSocketOption(QAbstractSocket::MulticastTtlOption, 0); // stay on this machine
        QTimer timer;
        quint16 seq = 0;
        quint32 index = 0;
        int sendFailures = 0;
        connect(&timer, &QTimer::timeout, this, [&] {
            QByteArray p(12, '\0');
            p[0] = '\x80';
            p[1] = 33;
            qToBigEndian<quint16>(seq++, p.data() + 2);
            p += makeTsPackets(index, 7);
            index += 7;
            if (sender.writeDatagram(p, group, port) < 0)
                ++sendFailures;
        });
        timer.start(2);
        QTRY_VERIFY(sink.data.size() > 188 * 7 * 50);
        timer.stop();

        stream.retune(tune(474));
        QVERIFY(errors.wait(1000));
        stream.close();
        QVERIFY(waitForState(stream, Stream::State::Idle));
        sink.data += stream.readAll();
        verifyInOrder(sink.data, 7, quint64(sendFailures));
    }

    void multicastReceiveNeedsGroup()
    {
        Stream::Options o;
        o.transport = Stream::Transport::MulticastReceive;
        Stream stream(o);
        stream.open({});
        QVERIFY(waitForState(stream, Stream::State::Failed));
    }

    void http()
    {
        FakeHttpServer server;
        FakeHttpStreamer streamer(server);
        Stream stream(httpOptions(server));
        Sink sink(stream);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QCOMPARE(streamer.targets.value(0), "/?freq=538&bw=8&msys=dvbt2&pids=0,16,17");
        QVERIFY(stream.transportDescription().startsWith(u"HTTP http://127.0.0.1:"));
        QTRY_VERIFY(sink.data.size() > 188 * 500);
        stream.close();
        QVERIFY(waitForState(stream, Stream::State::Idle));
        // Stopping is closing the connection (spec 3.5.16).
        QTRY_COMPARE(streamer.closed, 1);
        sink.data += stream.readAll();
        verifyContinuous(sink.data);
        QCOMPARE(stream.statistics().bytes, quint64(sink.data.size()));
        QVERIFY(!stream.signalStatus());
    }

    void httpRetune()
    {
        FakeHttpServer server;
        FakeHttpStreamer streamer(server);
        Stream stream(httpOptions(server));
        Sink sink(stream);
        QSignalSpy retuned(&stream, &Stream::retuned);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QTRY_VERIFY(sink.data.size() > 188 * 100);

        // The tuner is not free yet right after the old request closed.
        streamer.busyReplies = 2;
        stream.retune(tune(474));
        QVERIFY(retuned.wait(5000));
        QCOMPARE(streamer.targets.size(), 4);
        QCOMPARE(streamer.targets.last(), "/?freq=474&bw=8&msys=dvbt2&pids=0,16,17");
        QCOMPARE(stream.state(), Stream::State::Playing);
        const qsizetype before = sink.data.size();
        QTRY_VERIFY(sink.data.size() > before + 188 * 100);
        // Old and new stream meet at a packet boundary.
        bool aligned = false;
        tsPacketIndexes(sink.data, &aligned);
        QVERIFY(aligned);
    }

    void httpNotFound()
    {
        FakeHttpServer server;
        FakeHttpStreamer streamer(server);
        streamer.status = 404;
        Stream stream(httpOptions(server));
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Failed));
        QCOMPARE(stream.lastError().kind, Error::Kind::NotFound);
        QCOMPARE(streamer.targets.size(), 1);
    }

    void httpBusy()
    {
        FakeHttpServer server;
        FakeHttpStreamer streamer(server);
        streamer.busyReplies = 100;
        Stream stream(httpOptions(server));
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Failed, 8000));
        const Error e = stream.lastError();
        QCOMPARE(e.kind, Error::Kind::ServiceUnavailable);
        QCOMPARE(e.parameters.noMore, QStringList{QStringLiteral("frontends")});
        QVERIFY(streamer.targets.size() > 1);
    }

    void httpServerEndsStream()
    {
        FakeHttpServer server;
        FakeHttpStreamer streamer(server);
        streamer.endAfterChunks = 20;
        Stream stream(httpOptions(server));
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QVERIFY(waitForState(stream, Stream::State::Failed));
        QCOMPARE(stream.lastError().kind, Error::Kind::Network);
    }
};

QTEST_GUILESS_MAIN(TestTransports)
#include "tst_transports.moc"
