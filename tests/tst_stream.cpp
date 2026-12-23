// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "fakeserver.h"

#include <satip/stream.h>

#include <QSignalSpy>
#include <QTest>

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

// Reads everything the stream delivers.
struct Sink
{
    explicit Sink(Stream &s)
    {
        QObject::connect(&s, &Stream::readyRead, &s, [this, &s] { data += s.readAll(); });
    }
    QByteArray data;
};

}

class TestStream : public QObject
{
    Q_OBJECT

private:
    Stream::Options options(const FakeRtspServer &server)
    {
        Stream::Options o;
        o.host = QStringLiteral("127.0.0.1");
        o.rtspPort = server.port();
        o.requestTimeoutMs = 1000;
        o.deadAfterMs = 500;
        o.busyRetryDelayMs = 50;
        return o;
    }

private slots:
    void initTestCase()
    {
        qRegisterMetaType<satip::Error>();
        qRegisterMetaType<satip::SignalStatus>();
        qRegisterMetaType<satip::Stream::State>();
    }

    void playAndClose()
    {
        FakeRtspServer server;
        Stream stream(options(server));
        Sink sink(stream);
        QSignalSpy signal(&stream, &Stream::signalStatusChanged);

        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QCOMPARE(stream.streamId(), 7);
        QVERIFY(!stream.sessionId().isEmpty());

        QCOMPARE(server.requests.size(), 2);
        const auto &setup = server.requests[0];
        QCOMPARE(setup.method, "SETUP");
        QCOMPARE(setup.uri, QByteArray("rtsp://127.0.0.1:") + QByteArray::number(server.port())
                                + "/?freq=538&bw=8&msys=dvbt2&pids=0,16,17");
        QVERIFY(setup.transport.startsWith("RTP/AVP;unicast;client_port="));
        const quint16 rtpPort = quint16(setup.transport.mid(setup.transport.indexOf('=') + 1).split('-')[0].toUInt());
        QCOMPARE(rtpPort % 2, 0);
        QCOMPARE(server.requests[1].method, "PLAY");
        QVERIFY(server.requests[1].uri.endsWith("/stream=7"));
        QCOMPARE(server.requests[1].session, stream.sessionId());

        QTRY_VERIFY(sink.data.size() >= 188 * 7 * 100);
        QVERIFY(signal.wait(1000) || signal.size() > 0);
        const SignalStatus s = *stream.signalStatus();
        QCOMPARE(s.fe, 1);
        QVERIFY(s.lock);
        QCOMPARE(s.level, 200);
        QCOMPARE(s.quality, 15);
        QCOMPARE(s.tuning.msys, DeliverySystem::DvbT2);

        stream.close();
        QVERIFY(waitForState(stream, Stream::State::Idle));
        QCOMPARE(server.requests.last().method, "TEARDOWN");
        QVERIFY(server.requests.last().uri.endsWith("/stream=7"));
        QVERIFY(!server.playing());
        sink.data += stream.readAll();

        bool aligned = false;
        const QList<quint32> indexes = tsPacketIndexes(sink.data, &aligned);
        QVERIFY(aligned);
        for (int i = 0; i < indexes.size(); ++i)
            QCOMPARE(indexes[i], quint32(i));

        const StreamStatistics st = stream.statistics();
        QCOMPARE(st.rtp.lost, 0u);
        QCOMPARE(st.rtp.reordered, 0u);
        QCOMPARE(st.bytes, quint64(sink.data.size()));
        QVERIFY(st.rtcpPackets > 0);
        QVERIFY(st.receiveBufferSize > 0);
    }

    void retuneInSession()
    {
        FakeRtspServer server;
        Stream stream(options(server));
        QSignalSpy retuned(&stream, &Stream::retuned);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        const QByteArray session = stream.sessionId();

        stream.retune(tune(474));
        QVERIFY(retuned.wait(2000));
        QCOMPARE(server.lastQuery(), "freq=474&bw=8&msys=dvbt2&pids=0,16,17");
        QCOMPARE(server.count("SETUP"), 1);
        const auto &play = server.requests.last();
        QCOMPARE(play.method, "PLAY");
        QVERIFY(play.uri.endsWith("/stream=7?freq=474&bw=8&msys=dvbt2&pids=0,16,17"));
        QCOMPARE(play.session, session);
        QCOMPARE(stream.state(), Stream::State::Playing);
    }

    void retunesCoalesce()
    {
        FakeRtspServer server;
        Stream stream(options(server));
        QSignalSpy retuned(&stream, &Stream::retuned);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        // Zapping fast: only the first and the last need to go out.
        for (int f = 474; f < 480; ++f)
            stream.retune(tune(f));
        QTRY_COMPARE(server.lastQuery(), QByteArray("freq=479&bw=8&msys=dvbt2&pids=0,16,17"));
        QTest::qWait(100);
        QVERIFY(server.count("PLAY") <= 3);
    }

    void retuneRefused()
    {
        FakeRtspServer server;
        server.playStatus = 403;
        Stream stream(options(server));
        QSignalSpy errors(&stream, &Stream::errorOccurred);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        stream.retune(tune(9999));
        QVERIFY(errors.wait(2000));
        QCOMPARE(errors.first().first().value<Error>().kind, Error::Kind::Forbidden);
        QCOMPARE(stream.state(), Stream::State::Playing);
    }

    void retuneDuringOpen()
    {
        FakeRtspServer server;
        Stream stream(options(server));
        stream.open(tune(538));
        stream.retune(tune(474));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QTRY_COMPARE(server.lastQuery(), QByteArray("freq=474&bw=8&msys=dvbt2&pids=0,16,17"));
    }

    void keepAlive()
    {
        FakeRtspServer server;
        server.sessionTimeout = 2;
        Stream stream(options(server));
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QTRY_VERIFY_WITH_TIMEOUT(server.count("OPTIONS") >= 2, 5000);
        const auto &options = server.requests.last();
        QCOMPARE(options.method, "OPTIONS");
        QCOMPARE(options.session, stream.sessionId());
        QCOMPARE(options.uri, QByteArray("rtsp://127.0.0.1:") + QByteArray::number(server.port()) + "/");
    }

    void sessionLostSetsUpAgain()
    {
        FakeRtspServer server;
        server.sessionTimeout = 2;
        Stream stream(options(server));
        Sink sink(stream);
        QSignalSpy states(&stream, &Stream::stateChanged);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        const QByteArray first = stream.sessionId();
        server.answerOptionsWith454 = true;
        QTRY_COMPARE_WITH_TIMEOUT(server.count("SETUP"), 2, 5000);
        server.answerOptionsWith454 = false;
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QTRY_VERIFY(stream.sessionId() != first);
        // The new SETUP keeps the tuning.
        QCOMPARE(server.lastQuery(), "freq=538&bw=8&msys=dvbt2&pids=0,16,17");
        const int before = sink.data.size();
        QTRY_VERIFY(sink.data.size() > before + 188 * 7 * 20);
    }

    void retuneAfterSessionLost()
    {
        FakeRtspServer server;
        Stream stream(options(server));
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        server.dropSession();
        stream.retune(tune(474));
        QTRY_COMPARE(server.count("SETUP"), 2);
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QCOMPARE(server.lastQuery(), "freq=474&bw=8&msys=dvbt2&pids=0,16,17");
    }

    void serverClosesConnection()
    {
        FakeRtspServer server;
        server.closeAfterReply = true;
        server.sessionTimeout = 2;
        Stream stream(options(server));
        QSignalSpy retuned(&stream, &Stream::retuned);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        stream.retune(tune(474));
        QVERIFY(retuned.wait(2000));
        QTRY_VERIFY_WITH_TIMEOUT(server.count("OPTIONS") >= 1, 4000);
        QCOMPARE(stream.state(), Stream::State::Playing);
        stream.close();
        QVERIFY(waitForState(stream, Stream::State::Idle));
        QCOMPARE(server.count("TEARDOWN"), 1);
    }

    void noFrontends()
    {
        FakeRtspServer server;
        server.setupStatus = 503;
        server.setupErrorBody = "No-More: frontends";
        Stream stream(options(server));
        QSignalSpy errors(&stream, &Stream::errorOccurred);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Failed));
        QCOMPARE(errors.size(), 1);
        const Error e = stream.lastError();
        QCOMPARE(e.kind, Error::Kind::ServiceUnavailable);
        QCOMPARE(e.status, 503);
        QCOMPARE(e.parameters.noMore, QStringList{QStringLiteral("frontends")});

        // A failed stream can be opened again.
        server.setupStatus = 200;
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QVERIFY(!stream.lastError().isError());
    }

    void busyTunerRetried()
    {
        FakeRtspServer server;
        server.busySetups = 2;
        Stream stream(options(server));
        QSignalSpy errors(&stream, &Stream::errorOccurred);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QCOMPARE(server.count("SETUP"), 3);
        QCOMPARE(errors.size(), 0);
    }

    void closeWhileWaitingForTuner()
    {
        FakeRtspServer server;
        server.busySetups = 100;
        Stream::Options o = options(server);
        o.busyRetryDelayMs = 300;
        Stream stream(o);
        stream.open(tune(538));
        QTRY_COMPARE(server.count("SETUP"), 1);
        stream.close();
        QVERIFY(waitForState(stream, Stream::State::Idle));
        QTest::qWait(500);
        QCOMPARE(server.count("SETUP"), 1);
    }

    void requestTimeout()
    {
        FakeRtspServer server;
        server.ignoreRequests = true;
        Stream stream(options(server));
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Failed));
        QCOMPARE(stream.lastError().kind, Error::Kind::Timeout);
    }

    void connectionRefused()
    {
        Stream::Options o;
        o.host = QStringLiteral("127.0.0.1");
        o.rtspPort = 1;
        o.requestTimeoutMs = 1000;
        Stream stream(o);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Failed));
        const auto kind = stream.lastError().kind;
        QVERIFY(kind == Error::Kind::Network || kind == Error::Kind::Timeout);
    }

    void lossAndReorder()
    {
        FakeRtspServer server;
        server.dropEvery = 50;
        server.swapEvery = 13;
        server.duplicateEvery = 17;
        Stream stream(options(server));
        Sink sink(stream);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QTRY_VERIFY(server.packetsSent() > 7 * 400);
        stream.close();
        QVERIFY(waitForState(stream, Stream::State::Idle));
        sink.data += stream.readAll();

        const StreamStatistics st = stream.statistics();
        QVERIFY(st.rtp.lost > 0);
        QVERIFY(st.rtp.reordered > 0);
        QVERIFY(st.rtp.duplicates + st.rtp.late > 0);

        // In order, and a gap only where a packet was dropped.
        const QList<quint32> indexes = tsPacketIndexes(sink.data);
        int gaps = 0;
        for (int i = 1; i < indexes.size(); ++i) {
            QVERIFY2(indexes[i] > indexes[i - 1], qPrintable(QString::number(i)));
            if (indexes[i] != indexes[i - 1] + 1) {
                QCOMPARE(indexes[i] - indexes[i - 1], 1u + quint32(server.tsPerRtp));
                ++gaps;
            }
        }
        QCOMPARE(quint64(gaps), st.rtp.lost);
    }

    void emptyPacketsKeepItAlive()
    {
        FakeRtspServer server;
        server.emptyEvery = 1; // no signal: only empty packets
        server.packetsPerTick = 1;
        Stream stream(options(server));
        QSignalSpy alive(&stream, &Stream::aliveChanged);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        // The first packet may come in while we wait for Playing.
        QTRY_VERIFY_WITH_TIMEOUT(!alive.isEmpty(), 2000);
        QCOMPARE(alive.first().first().toBool(), true);
        QTest::qWait(800);
        QCOMPARE(alive.size(), 1);
        QCOMPARE(stream.bytesAvailable(), 0);
        // Slow machines fire the fake server's timer less often.
        QTRY_VERIFY_WITH_TIMEOUT(stream.statistics().rtp.emptyPackets > 50, 5000);
    }

    void deadStream()
    {
        FakeRtspServer server;
        Stream stream(options(server));
        QSignalSpy alive(&stream, &Stream::aliveChanged);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QTRY_COMPARE(alive.size(), 1);
        server.sendData = false;
        QTRY_COMPARE_WITH_TIMEOUT(alive.size(), 2, 2000);
        QCOMPARE(alive.last().first().toBool(), false);
        QCOMPARE(stream.state(), Stream::State::Playing);
        server.sendData = true;
        QTRY_COMPARE_WITH_TIMEOUT(alive.size(), 3, 2000);
        QCOMPARE(alive.last().first().toBool(), true);
    }

    void closeWhileOpening()
    {
        FakeRtspServer server;
        Stream stream(options(server));
        QSignalSpy states(&stream, &Stream::stateChanged);
        stream.open(tune(538));
        stream.close();
        // open() and close() only queue the work, so the state is Idle at first;
        // wait for the engine to come back to it.
        QTRY_VERIFY_WITH_TIMEOUT(!states.isEmpty() && states.last().first().value<Stream::State>() == Stream::State::Idle,
                                 5000);
        QTest::qWait(100);
        // Whatever got set up was torn down again.
        QVERIFY(!server.playing());
        if (server.count("SETUP") > 0)
            QCOMPARE(server.count("TEARDOWN"), 1);
    }

    void destructorTearsDown()
    {
        FakeRtspServer server;
        {
            Stream stream(options(server));
            stream.open(tune(538));
            QVERIFY(waitForState(stream, Stream::State::Playing));
        }
        QTRY_COMPARE(server.count("TEARDOWN"), 1);
    }

    void joinExisting()
    {
        FakeRtspServer server;
        Stream::Options o = options(server);
        o.joinStreamId = 7;
        Stream stream(o);
        QSignalSpy errors(&stream, &Stream::errorOccurred);
        stream.open(TuneRequest{});
        QVERIFY(waitForState(stream, Stream::State::Playing));
        QCOMPARE(server.requests[0].uri, QByteArray("rtsp://127.0.0.1:") + QByteArray::number(server.port()) + "/stream=7");
        stream.retune(tune(474));
        QVERIFY(errors.wait(1000));
        QCOMPARE(server.count("PLAY"), 1);
    }

    void fixedClientPort()
    {
        FakeRtspServer server;
        Stream::Options o = options(server);
        o.clientPort = 45001; // odd: the even one below is used
        Stream stream(o);
        stream.open(tune(538));
        QVERIFY(waitForState(stream, Stream::State::Playing));
        const QByteArray t = server.requests[0].transport;
        QVERIFY2(t.contains("client_port=45000-45001") || t.contains("client_port=4500"), t.constData());
        QCOMPARE(t.mid(t.indexOf('=') + 1).split('-')[0].toUInt() % 2, 0u);
    }
};

QTEST_GUILESS_MAIN(TestStream)
#include "tst_stream.moc"
