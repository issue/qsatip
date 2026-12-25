// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "testutil.h"

#include <satip/rtsp.h>
#include <satip/tunerequest.h>

#include <QRegularExpression>

#include <limits>

using namespace satip;

namespace {

RtspResponse parseOne(const QByteArray &data)
{
    RtspResponseParser parser;
    parser.append(data);
    const auto result = parser.next();
    if (result != RtspResponseParser::Result::Response)
        qFatal("expected a response, got %d: %s", int(result), qPrintable(parser.errorString()));
    return parser.takeResponse();
}

QByteArray appendixB(const char *name)
{
    return readTestFile(QStringLiteral("spec/appendix-b/%1.bin").arg(QLatin1String(name)));
}

}

class TestRtsp : public QObject
{
    Q_OBJECT

private slots:
    void unicastSetupReply()
    {
        // Appendix B example 1, reply to the SETUP.
        const RtspResponse r = parseOne(appendixB("example1-01-response"));
        QCOMPARE(r.status, 200);
        QCOMPARE(r.reason, u"OK");
        QCOMPARE(r.cseq(), 1);
        QCOMPARE(r.streamId(), 20);
        QCOMPARE(r.headers.value("date"), QByteArray("Sat, Jan 01 2000 01:31:47 GMT"));

        const auto session = r.session();
        QVERIFY(session);
        QCOMPARE(session->id, QByteArray("FD2C298E"));
        QCOMPARE(session->timeout, 60);
        QVERIFY(!session->timeoutGiven);

        const auto t = r.transport();
        QVERIFY(t);
        QCOMPARE(t->mode, Transport::Mode::Unicast);
        QCOMPARE(t->destination, QHostAddress(QStringLiteral("192.168.128.100")));
        QCOMPARE(t->source, QHostAddress(QStringLiteral("192.168.128.192")));
        QCOMPARE(t->clientPort, PortPair(37786, 37787));
        QCOMPARE(t->serverPort, PortPair(6970, 6971));
        QCOMPARE(t->toString(), r.headers.value("Transport"));
        QVERIFY(!r.error().isError());
    }

    void multicastSetupReply()
    {
        const RtspResponse r = parseOne(appendixB("example2-01-response"));
        QCOMPARE(r.streamId(), 25);
        QCOMPARE(r.session()->id, QByteArray("62EBC2D8"));
        const auto t = r.transport();
        QVERIFY(t);
        QCOMPARE(t->mode, Transport::Mode::Multicast);
        QCOMPARE(t->destination, QHostAddress(QStringLiteral("224.16.16.1")));
        QCOMPARE(t->port, PortPair(42128, 42129));
        QCOMPARE(t->ttl, 5);
        QCOMPARE(t->toString(), r.headers.value("Transport"));
    }

    void playReply()
    {
        const RtspResponse r = parseOne(appendixB("example1-02-response"));
        QCOMPARE(r.cseq(), 2);
        QCOMPARE(r.headers.value("RTP-Info"), QByteArray("url=rtsp://192.168.128.192/stream=20;seq=38254;rtptime=2821987743"));
    }

    void requestLinesMatchSpec_data()
    {
        QTest::addColumn<QString>("file");
        for (const char *name : {"example1-01-request", "example1-02-request", "example1-03-request", "example1-04-request",
                                 "example1-05-request", "example1-06-request", "example2-01-request",
                                 "example2-02-request", "example2-03-request"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }

    void requestLinesMatchSpec()
    {
        // Parse the spec's request line, rebuild it from TuneRequest and
        // rtspUri(), and expect the same bytes.
        QFETCH(QString, file);
        const QByteArray data = readTestFile(QStringLiteral("spec/appendix-b/%1.bin").arg(file));
        const QByteArray requestLine = data.left(data.indexOf("\r\n"));

        static const QRegularExpression re(QStringLiteral("^(\\w+) rtsp://([^:/]+):(\\d+)/(?:stream=(\\d+))?(?:\\?(\\S*))? RTSP/1.0$"));
        const auto m = re.match(QString::fromLatin1(requestLine));
        QVERIFY2(m.hasMatch(), requestLine.constData());

        std::optional<int> streamId;
        if (m.hasCaptured(4))
            streamId = m.captured(4).toInt();
        QString query;
        if (m.hasCaptured(5)) {
            const auto tune = TuneRequest::fromQuery(m.captured(5));
            QVERIFY(tune);
            query = tune->toQuery();
        }

        RtspRequest req;
        req.method = m.captured(1).toLatin1();
        req.uri = rtspUri(m.captured(2), quint16(m.captured(3).toUInt()), streamId, query);
        const QByteArray built = req.serialize(1);
        QCOMPARE(built.left(built.indexOf("\r\n")), requestLine);
    }

    void requestTransportRoundTrip()
    {
        for (const char *file : {"example1-01-request", "example2-01-request"}) {
            const QByteArray data = appendixB(file);
            const qsizetype start = data.indexOf("Transport: ") + 11;
            const QByteArray value = data.mid(start, data.indexOf("\r\n", start) - start);
            const auto t = Transport::parse(value);
            QVERIFY(t);
            QCOMPARE(t->toString(), value);
        }
    }

    void serialize()
    {
        RtspRequest req;
        req.method = "OPTIONS";
        req.uri = rtspUri(QStringLiteral("192.168.178.57"), 554);
        req.headers.add("Session", "2180f601c42957d");
        QCOMPARE(req.serialize(5), QByteArray("OPTIONS rtsp://192.168.178.57:554/ RTSP/1.0\r\n"
                                              "CSeq: 5\r\n"
                                              "Session: 2180f601c42957d\r\n"
                                              "\r\n"));
        QCOMPARE(rtspUri(QStringLiteral("fe80::1"), 554, 3), QByteArray("rtsp://[fe80::1]:554/stream=3"));
    }

    void allRepliesByteByByte()
    {
        // Every Appendix B reply in one stream, fed one byte at a time.
        QByteArray stream;
        QList<int> expectedCseq;
        for (int example : {1, 2}) {
            const int count = example == 1 ? 6 : 3;
            for (int i = 1; i <= count; ++i) {
                stream += readTestFile(QStringLiteral("spec/appendix-b/example%1-%2-response.bin").arg(example).arg(i, 2, 10, QLatin1Char('0')));
                expectedCseq.append(i);
            }
        }

        RtspResponseParser parser;
        QList<int> seen;
        for (char c : stream) {
            parser.append(QByteArray(1, c));
            for (;;) {
                const auto result = parser.next();
                if (result == RtspResponseParser::Result::NeedMore)
                    break;
                QCOMPARE(result, RtspResponseParser::Result::Response);
                seen.append(parser.takeResponse().cseq().value_or(-1));
            }
        }
        QCOMPARE(seen, expectedCseq);
    }

    void compactHeaders()
    {
        // Spec 3.5.2: no space after the colon, timeout given.
        const RtspResponse r = parseOne(crlf("RTSP/1.0 200 OK\n"
                                             "Session:2166e663b4be550;timeout=30\n"
                                             "com.ses.streamID:2\n"
                                             "Transport:RTP/AVP;unicast;client_port=8220-8221\n"
                                             "CSeq:1\n"
                                             "\n"));
        QCOMPARE(r.session()->id, QByteArray("2166e663b4be550"));
        QCOMPARE(r.session()->timeout, 30);
        QVERIFY(r.session()->timeoutGiven);
        QCOMPARE(r.streamId(), 2);
        QCOMPARE(r.transport()->clientPort, PortPair(8220, 8221));
        QCOMPARE(r.cseq(), 1);
    }

    void lfOnly()
    {
        const RtspResponse r = parseOne("RTSP/1.0 200 OK\nCSeq: 4\nPublic: OPTIONS, DESCRIBE, SETUP, PLAY, TEARDOWN\n\n");
        QCOMPARE(r.cseq(), 4);
        QCOMPARE(r.headers.value("public"), QByteArray("OPTIONS, DESCRIBE, SETUP, PLAY, TEARDOWN"));
    }

    void checkSyntax()
    {
        const RtspResponse r = parseOne(crlf("RTSP/1.0 400 Bad Request\n"
                                             "CSeq: 6\n"
                                             "Content-Type: text/parameters\n"
                                             "Content-Length: 19\n"
                                             "\n"
                                             "Check-Syntax: strem"));
        const Error e = r.error();
        QCOMPARE(e.kind, Error::Kind::BadRequest);
        QCOMPARE(e.status, 400);
        QCOMPARE(e.parameters.checkSyntax, u"strem");
    }

    void outOfRange()
    {
        const RtspResponse r = parseOne(crlf("RTSP/1.0 403 Forbidden\n"
                                             "Cseq: 7\n"
                                             "Content-Type: text/parameters\n"
                                             "Content-Length: 23\n"
                                             "\n"
                                             "Out-of-Range: freq pids"));
        QCOMPARE(r.cseq(), 7);
        const Error e = r.error();
        QCOMPARE(e.kind, Error::Kind::Forbidden);
        QCOMPARE(e.parameters.outOfRange, QStringList({QStringLiteral("freq"), QStringLiteral("pids")}));
    }

    void noMoreWithoutContentLength()
    {
        // Spec 3.5.14.2: the 503 body comes without Content-Length, and here
        // another reply follows in the same read.
        RtspResponseParser parser;
        parser.append(crlf("RTSP/1.0 503 Service Unavailable\n"
                           "CSeq: 19\n"
                           "\n"
                           "No-More: frontends\n"
                           "RTSP/1.0 200 OK\n"
                           "CSeq: 20\n"
                           "\n"));
        QCOMPARE(parser.next(), RtspResponseParser::Result::Response);
        const RtspResponse r = parser.takeResponse();
        QCOMPARE(r.status, 503);
        const Error e = r.error();
        QCOMPARE(e.kind, Error::Kind::ServiceUnavailable);
        QCOMPARE(e.parameters.noMore, QStringList{QStringLiteral("frontends")});
        QCOMPARE(parser.next(), RtspResponseParser::Result::Response);
        QCOMPARE(parser.takeResponse().cseq(), 20);
        QCOMPARE(parser.next(), RtspResponseParser::Result::NeedMore);
    }

    void errorKinds_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<int>("kind");
        QTest::newRow("404") << 404 << int(Error::Kind::NotFound);
        QTest::newRow("453") << 453 << int(Error::Kind::NotEnoughBandwidth);
        QTest::newRow("454") << 454 << int(Error::Kind::SessionNotFound);
        QTest::newRow("461") << 461 << int(Error::Kind::Status);
        QTest::newRow("200") << 200 << int(Error::Kind::None);
    }

    void errorKinds()
    {
        QFETCH(int, status);
        QFETCH(int, kind);
        QCOMPARE(int(Error::fromStatus(status, QStringLiteral("x")).kind), kind);
    }

    void describeWithBody()
    {
        const QByteArray sdp = crlf("v=0\n"
                                    "o=- 35781181 35781181 IN IP4 192.168.178.57\n"
                                    "s=SatIPServer:1 4\n"
                                    "t=0 0\n");
        QByteArray reply = crlf("RTSP/1.0 200 OK\n"
                                "Content-Type:application/sdp\n"
                                "Content-Base:rtsp://192.168.178.57/\n"
                                "CSeq:7\n");
        reply += "Content-Length:" + QByteArray::number(sdp.size()) + "\r\n\r\n" + sdp;

        RtspResponseParser parser;
        parser.append(reply.left(reply.size() - 5));
        QCOMPARE(parser.next(), RtspResponseParser::Result::NeedMore);
        parser.append(reply.right(5));
        QCOMPARE(parser.next(), RtspResponseParser::Result::Response);
        QCOMPARE(parser.takeResponse().body, sdp);
    }

    void interleaved()
    {
        RtspResponseParser parser;
        QByteArray data;
        data += QByteArray("$\x00\x00\x04", 4) + "abcd";
        data += "RTSP/1.0 200 OK\r\nCSeq: 3\r\n\r\n";
        data += QByteArray("$\x01\x00\x02", 4) + "xy";

        parser.append(data.left(6));
        QCOMPARE(parser.next(), RtspResponseParser::Result::NeedMore);
        parser.append(data.mid(6));

        QCOMPARE(parser.next(), RtspResponseParser::Result::Interleaved);
        InterleavedFrame f = parser.takeFrame();
        QCOMPARE(f.channel, quint8(0));
        QCOMPARE(f.data, QByteArray("abcd"));
        QCOMPARE(parser.next(), RtspResponseParser::Result::Response);
        QCOMPARE(parser.takeResponse().cseq(), 3);
        QCOMPARE(parser.next(), RtspResponseParser::Result::Interleaved);
        f = parser.takeFrame();
        QCOMPARE(f.channel, quint8(1));
        QCOMPARE(f.data, QByteArray("xy"));
    }

    void garbageSkipped()
    {
        const RtspResponse r = parseOne("\r\nhello\r\nRTSP/1.0 200 OK\r\nCSeq: 9\r\n\r\n");
        QCOMPARE(r.cseq(), 9);
    }

    void badInput()
    {
        RtspResponseParser parser;
        parser.append("RTSP/1.0 abc OK\r\n\r\n");
        QCOMPARE(parser.next(), RtspResponseParser::Result::Error);

        parser.reset();
        parser.append("RTSP/1.0 200 OK\r\nX: " + QByteArray(RtspResponseParser::MaxHeaderSize, 'a'));
        QCOMPARE(parser.next(), RtspResponseParser::Result::Error);

        parser.reset();
        parser.append("RTSP/1.0 200 OK\r\nContent-Length: -1\r\n\r\n");
        QCOMPARE(parser.next(), RtspResponseParser::Result::Error);

        for (const qint64 length : {qint64(RtspResponseParser::MaxBodySize) + 1, std::numeric_limits<qint64>::max()}) {
            parser.reset();
            parser.append("RTSP/1.0 200 OK\r\nContent-Length: " + QByteArray::number(length) + "\r\n\r\nab");
            QCOMPARE(parser.next(), RtspResponseParser::Result::Error);
            QCOMPARE(parser.next(), RtspResponseParser::Result::NeedMore);
        }
    }

    void transportVariants()
    {
        auto t = Transport::parse("RTP/AVP/TCP;unicast;interleaved=0-1");
        QVERIFY(t);
        QCOMPARE(t->profile, QByteArray("RTP/AVP/TCP"));
        QCOMPARE(t->interleaved, PortPair(0, 1));

        t = Transport::parse("RTP/AVP;multicast;destination=239.0.0.3;port=1500;ttl=2;mode=play");
        QVERIFY(t);
        QCOMPARE(t->port, PortPair(1500, 1501));
        QCOMPARE(t->other, QList<QByteArray>{"mode=play"});

        QVERIFY(!Transport::parse("RAW/RAW/UDP;unicast"));
        QVERIFY(!SessionHeader::parse(""));
        QCOMPARE(SessionHeader::parse("12345678; timeout = 0")->timeout, 0);
    }
};

QTEST_GUILESS_MAIN(TestRtsp)
#include "tst_rtsp.moc"
