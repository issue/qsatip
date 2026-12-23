// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "testutil.h"

#include <satip/signalstatus.h>

#include <QtEndian>

using namespace satip;

namespace {

QByteArray rtcpHeader(int count, int type, int lengthWords)
{
    QByteArray h(4, '\0');
    h[0] = char(0x80 | count);
    h[1] = char(type);
    qToBigEndian<quint16>(quint16(lengthWords), h.data() + 2);
    return h;
}

QByteArray senderReport()
{
    QByteArray p = rtcpHeader(0, 200, 6);
    p += QByteArray(24, '\x11');
    return p;
}

QByteArray sdes()
{
    // One chunk: SSRC, CNAME "srv", end, padded to 4 bytes.
    QByteArray body = QByteArray("\x00\x00\x00\x01", 4) + QByteArray("\x01\x03srv\x00", 6);
    while (body.size() % 4)
        body += '\0';
    return rtcpHeader(1, 202, body.size() / 4) + body;
}

QByteArray app(const QByteArray &name, const QByteArray &text, int declaredLength = -1)
{
    QByteArray body = QByteArray("\x00\x00\x00\x01", 4) + name;
    QByteArray idAndLength(4, '\0');
    qToBigEndian<quint16>(quint16(declaredLength < 0 ? text.size() : declaredLength), idAndLength.data() + 2);
    body += idAndLength + text;
    while (body.size() % 4)
        body += '\0';
    return rtcpHeader(0, 204, body.size() / 4) + body;
}

}

class TestSignalStatus : public QObject
{
    Q_OBJECT

private slots:
    void satellite()
    {
        // Spec 3.5.15 example string.
        const auto s = SignalStatus::fromFmtp(u"ver=1.0;src=1;tuner=1,240,1,7,12402,v,dvbs,,,,27500,34;pids=0,16,56,112,168,1709");
        QVERIFY(s);
        QCOMPARE(s->versionMajor, 1);
        QCOMPARE(s->versionMinor, 0);
        QCOMPARE(s->src, 1);
        QCOMPARE(s->fe, 1);
        QCOMPARE(s->level, 240);
        QVERIFY(s->lock);
        QCOMPARE(s->quality, 7);
        QCOMPARE(s->tuning.freq, 12402.0);
        QCOMPARE(s->tuning.pol, Polarization::Vertical);
        QCOMPARE(s->tuning.msys, DeliverySystem::DvbS);
        QVERIFY(!s->tuning.mtype);
        QVERIFY(!s->tuning.plts);
        QCOMPARE(s->tuning.sr, 27500);
        QCOMPARE(s->tuning.fec, Fec::F34);
        QCOMPARE(s->pids, PidList::of({0, 16, 56, 112, 168, 1709}));
        QCOMPARE(qRound(s->levelPercent()), 94);
    }

    void satelliteS2()
    {
        // Spec 3.5.7, with "25" for the roll-off.
        const auto s = SignalStatus::fromFmtp(u"ver=1.0;src=2;tuner=2,221,1,6,11758,h,dvbs2,8psk,off,25,27500,56;pids=all");
        QVERIFY(s);
        QCOMPARE(s->tuning.src, 2);
        QCOMPARE(s->tuning.msys, DeliverySystem::DvbS2);
        QCOMPARE(s->tuning.mtype, Modulation::Psk8);
        QCOMPARE(s->tuning.plts, false);
        QCOMPARE(s->tuning.ro, RollOff::R025);
        QCOMPARE(s->pids, PidList::all());

        const auto t = SignalStatus::fromFmtp(u"ver=1.0;src=1;tuner=1,123,1,4,10744.00,h,dvbs,qpsk,off,0.35,22000,56;pids=0,400,401,402");
        QVERIFY(t);
        QCOMPARE(t->tuning.freq, 10744.0);
        QCOMPARE(t->tuning.ro, RollOff::R035);
    }

    void terrestrial()
    {
        // Appendix C.
        const auto s = SignalStatus::fromFmtp(u"ver=1.1;tuner=1,240,1,7,754.00,8,dvbt,4k,16qam,116,23,,,;pids=0,16,56,112,168,1709");
        QVERIFY(s);
        QCOMPARE(s->versionMinor, 1);
        QVERIFY(!s->src);
        QCOMPARE(s->tuning.freq, 754.0);
        QCOMPARE(s->tuning.bw, 8.0);
        QCOMPARE(s->tuning.msys, DeliverySystem::DvbT);
        QCOMPARE(s->tuning.tmode, TransmissionMode::T4k);
        QCOMPARE(s->tuning.mtype, Modulation::Qam16);
        QCOMPARE(s->tuning.gi, GuardInterval::G1_16);
        QCOMPARE(s->tuning.fec, Fec::F23);
        QVERIFY(!s->tuning.plp);
        QVERIFY(!s->tuning.pol);

        const auto t2 = SignalStatus::fromFmtp(u"ver=1.1;tuner=1,180,1,12,490.00,8,dvbt2,32k,256qam,1128,35,0,1,0;pids=0");
        QVERIFY(t2);
        QCOMPARE(t2->tuning.plp, 0);
        QCOMPARE(t2->tuning.t2id, 1);
        QCOMPARE(t2->tuning.sm, false);
    }

    void cable()
    {
        // Appendix D.
        const auto s = SignalStatus::fromFmtp(u"ver=1.2;tuner=1,240,1,7,444.00,8,dvbc,256qam,6900,,,,0;pids=0,16,56,112,168,1709");
        QVERIFY(s);
        QCOMPARE(s->versionMinor, 2);
        QCOMPARE(s->tuning.msys, DeliverySystem::DvbC);
        QCOMPARE(s->tuning.mtype, Modulation::Qam256);
        QCOMPARE(s->tuning.sr, 6900);
        QCOMPARE(s->tuning.specinv, false);
        QVERIFY(!s->tuning.c2tft);
    }

    void notTuned()
    {
        const auto s = SignalStatus::fromFmtp(u"ver=1.0;src=1;tuner=1,0,0,0,0,,,,,,,;pids=");
        QVERIFY(s);
        QVERIFY(!s->lock);
        QVERIFY(!s->tuning.freq);
        QVERIFY(!s->tuning.msys);
        QCOMPARE(s->pids, PidList::none());
    }

    void rejected()
    {
        QVERIFY(!SignalStatus::fromFmtp(u"ver=1.0;src=1;pids=0"));
        QVERIFY(!SignalStatus::fromFmtp(u"ver=1.0;tuner=1,2"));
        QVERIFY(!SignalStatus::fromFmtp(u""));
    }

    void rtcpCompound()
    {
        const QByteArray text = "ver=1.0;src=1;tuner=1,240,1,7,12402,v,dvbs,,,,27500,34;pids=0,16,56,112,168,1709";
        const QByteArray packet = senderReport() + sdes() + app("SES1", text);
        QCOMPARE(findSes1String(packet), text);
        const auto s = parseRtcpSignalStatus(packet);
        QVERIFY(s);
        QCOMPARE(s->level, 240);
        QVERIFY(s->lock);
    }

    void rtcpStringOnBoundary()
    {
        // 80 bytes: fills the packet to a 32-bit boundary, so no NUL follows.
        QByteArray text = "ver=1.0;src=1;tuner=1,240,1,7,12402,v,dvbs,,,,27500,34;pids=0,16,56,112,168,1709";
        while (text.size() % 4)
            text += ",1";
        text.truncate(text.size() - text.size() % 4);
        const QByteArray packet = senderReport() + app("SES1", text);
        QCOMPARE(findSes1String(packet), text);
    }

    void rtcpOtherApp()
    {
        const QByteArray text = "ver=1.0;src=1;tuner=1,10,0,0,11000,h,dvbs2,8psk,on,0.35,27500,23;pids=all";
        const QByteArray packet = senderReport() + app("ABCD", "nothing") + app("SES1", text);
        QCOMPARE(findSes1String(packet), text);
    }

    void rtcpBadLength()
    {
        const QByteArray text = "ver=1.0;src=1;tuner=1,10,0,0,11000,h,dvbs2,8psk,on,0.35,27500,23;pids=all";
        // string_length larger than the packet is clamped to what is there.
        const QByteArray packet = app("SES1", text, 1000);
        QCOMPARE(findSes1String(packet), text);
    }

    void rtcpRejected()
    {
        QByteArray noApp = senderReport() + sdes();
        QVERIFY(!findSes1String(noApp));

        QByteArray badVersion = app("SES1", "ver=1.0");
        badVersion[0] = char(0x40);
        QVERIFY(!findSes1String(badVersion));

        QByteArray truncated = senderReport() + app("SES1", "ver=1.0;tuner=1,1,1,1,1");
        truncated.chop(8);
        QVERIFY(!findSes1String(truncated));

        QVERIFY(!findSes1String(QByteArray("\x80", 1)));
    }

    void sdpAllStreams()
    {
        // Spec 3.5.7 DESCRIBE example.
        const auto d = SdpDescription::parse(crlf("v=0\n"
                                                  "o=- 5678901234 7890123456 IN IP4 192.168.128.5\n"
                                                  "s=SatIPServer:1 4\n"
                                                  "t=0 0\n"
                                                  "m=video 5004 RTP/AVP 33\n"
                                                  "c=IN IP4 239.0.0.8/5\n"
                                                  "a=control:stream=0\n"
                                                  "a=fmtp:33 ver=1.0;src=1;tuner=1,240,1,7,12402,v,dvbs,,,,27500,34;pids=0,16,56,112,168,1709\n"
                                                  "a=inactive\n"
                                                  "m=video 5006 RTP/AVP 33\n"
                                                  "c=IN IP4 239.0.0.9/5\n"
                                                  "a=control:stream=1\n"
                                                  "a=fmtp:33 ver=1.0;src=1;tuner=1,240,1,7,12402,v,dvbs,,,,27500,34;pids=0,16,50,104,166,1707\n"
                                                  "a=sendonly\n"
                                                  "m=video 0 RTP/AVP 33\n"
                                                  "c=IN IP4 0.0.0.0\n"
                                                  "a=control:stream=2\n"
                                                  "a=fmtp:33 ver=1.0;src=1;tuner=1,240,1,7,12402,v,dvbs,,,,27500,34;pids=all\n"
                                                  "a=sendonly\n"
                                                  "m=video 5010 RTP/AVP 33\n"
                                                  "c=IN IP4 239.0.0.11/5\n"
                                                  "a=control:stream=3\n"
                                                  "a=fmtp:33 ver=1.0;src=2;tuner=2,221,1,6,11758,h,dvbs2,8psk,off,25,27500,56;pids=all\n"
                                                  "a=sendonly\n"));
        QVERIFY(d);
        QCOMPARE(d->origin, QHostAddress(QStringLiteral("192.168.128.5")));
        QCOMPARE(d->frontends, QList<int>{4});
        QCOMPARE(d->streams.size(), 4);
        QCOMPARE(d->streams[0].streamId, 0);
        QCOMPARE(d->streams[0].port, 5004);
        QCOMPARE(d->streams[0].address, QHostAddress(QStringLiteral("239.0.0.8")));
        QCOMPARE(d->streams[0].ttl, 5);
        QVERIFY(!d->streams[0].playing);
        QVERIFY(d->streams[1].playing);
        QCOMPARE(d->streams[2].port, 0);
        QVERIFY(!d->streams[2].ttl);
        QCOMPARE(d->streams[3].status->fe, 2);
        QCOMPARE(d->streams[3].status->tuning.msys, DeliverySystem::DvbS2);
    }

    void sdpFrontendsPerSystem()
    {
        const auto d = SdpDescription::parse("v=0\ns=SatIPServer:1 2,2,1\nt=0 0\n");
        QVERIFY(d);
        QCOMPARE(d->frontends, QList<int>({2, 2, 1}));
        QVERIFY(d->streams.isEmpty());
        QVERIFY(!SdpDescription::parse("v=0\ns=Something else\n"));
    }
};

QTEST_GUILESS_MAIN(TestSignalStatus)
#include "tst_signalstatus.moc"
