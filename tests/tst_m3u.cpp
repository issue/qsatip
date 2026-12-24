// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "testutil.h"

#include <satip/m3u.h>

using namespace satip;
using namespace Qt::StringLiterals;

class TestM3u : public QObject
{
    Q_OBJECT

private slots:
    void specUnicast()
    {
        // Appendix A, unicast example.
        const auto list = parseM3u("#EXTM3U\n"
                                   "#EXTINF:0,13. BBC World\n"
                                   "rtsp://192.168.1.202/?src=1&freq=11597&pol=v&msys=dvbs&mtype=qpsk&sr=22000&fec=56&pids=0,16,17,92,163,1858\n"
                                   "#EXTINF:0,14. Sky News\n"
                                   "rtsp://192.168.1.202/?src=1&freq=12604&pol=h&msys=dvbs&mtype=qpsk&sr=22000&fec=56&pids=0,1290,2290,7290,6290,5290\n"
                                   "#EXTINF:0,15. France24\n"
                                   "rtsp://192.168.1.202/stream=18\n");
        QCOMPARE(list.size(), 3);
        QCOMPARE(list[0].lcn, 13);
        QCOMPARE(list[0].name, u"BBC World");
        QCOMPARE(list[0].type, M3uEntry::Type::Rtsp);
        QCOMPARE(list[0].url.host(), u"192.168.1.202");
        QVERIFY(list[0].tune);
        QCOMPARE(list[0].tune->freq, 11597.0);
        QCOMPARE(list[0].tune->pids, PidList::of({0, 16, 17, 92, 163, 1858}));
        QCOMPARE(list[1].tune->pol, Polarization::Horizontal);
        QCOMPARE(list[2].lcn, 15);
        QCOMPARE(list[2].streamId, 18);
        QVERIFY(!list[2].tune);
    }

    void specMulticast()
    {
        const auto list = parseM3u("#EXTM3U\n"
                                   "#EXTINF:0,1. TF1\n"
                                   "rtp://232.0.1.17:8200\n"
                                   "#EXTINF:0,4. Das Erste\n"
                                   "rtp://239.35.129.11:10000\n");
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[0].type, M3uEntry::Type::Rtp);
        QCOMPARE(list[0].url.host(), u"232.0.1.17");
        QCOMPARE(list[0].url.port(), 8200);
        QVERIFY(!list[0].tune);
        QCOMPARE(list[1].name, u"Das Erste");
    }

    void satPiUtf8()
    {
        const QUrl server(u"http://192.0.2.82:8875/desc.xml"_s);
        const auto list = parseM3u(readTestFile("satpi/channellist-dvbt-utf8.m3u"), server);
        QCOMPARE(list.size(), 52);
        QCOMPARE(list[0].lcn, 1);
        QCOMPARE(list[0].name, u"Das Erste HD");
        QVERIFY(list[0].tune);
        QCOMPARE(list[0].tune->msys, DeliverySystem::DvbT2);
        QCOMPARE(list[0].tune->freq, 490.0);
        QCOMPARE(list[0].tune->bw, 8.0);
        QCOMPARE(list[0].tune->plp, 0);
        QCOMPARE(list[0].url.port(), 554);

        const auto br = std::find_if(list.begin(), list.end(), [](const M3uEntry &e) { return e.lcn == 11; });
        QVERIFY(br != list.end());
        QCOMPARE(br->name, u"BR Fernsehen S\u00fcd HD");

        for (const M3uEntry &e : list)
            QVERIFY2(e.tune, qPrintable(e.rawUrl));
    }

    void satPiLatin1Crlf()
    {
        const auto list = parseM3u(readTestFile("satpi/channellist-dvbs-latin1.m3u"));
        QCOMPARE(list.size(), 214);
        QCOMPARE(list[1].name, u"ZDF HD");
        QCOMPARE(list[1].tune->msys, DeliverySystem::DvbS2);
        QCOMPARE(list[1].tune->freq, 11362.0);
        QCOMPARE(list[1].tune->plts, true);

        const auto mdr = std::find_if(list.begin(), list.end(), [](const M3uEntry &e) { return e.lcn == 816; });
        QVERIFY(mdr != list.end());
        QCOMPARE(mdr->name, u"MDR TH\u00dcRINGEN");

        for (const M3uEntry &e : list) {
            QVERIFY(!e.name.contains(u'\r'));
            QVERIFY(!e.rawUrl.contains(u'\r'));
        }
    }

    void radioAttribute()
    {
        const auto list = parseM3u("#EXTM3U\n"
                                   "#EXTINF:0 radio=\"true\",1. WDR 2\n"
                                   "rtsp://@#1/?freq=386&msys=dvbc&pids=0,3820,3821\n"
                                   "#EXTINF:0,2. Radio Days\n"
                                   "rtsp://@#1/?freq=386&msys=dvbc&pids=0,3830,3831\n");
        QCOMPARE(list.size(), 2);
        QVERIFY(list[0].radio);
        QCOMPARE(list[0].name, u"WDR 2");
        QCOMPARE(*list[0].lcn, 1);
        QVERIFY(!list[1].radio); // the name doesn't count
    }

    void placeholderHost()
    {
        const QUrl server(u"http://192.0.2.5:8875/desc.xml"_s);
        const auto list = parseM3u("#EXTM3U\n"
                                   "#EXTINF:0,1. A\n"
                                   "rtsp://@#1/?src=1&freq=11494&pol=h&msys=dvbs2&mtype=8psk&sr=22000&fec=23&pids=0\n"
                                   "#EXTINF:0,2. B\n"
                                   "rtsp:///?freq=490&msys=dvbt2\n"
                                   "#EXTINF:0,3. C\n"
                                   "rtsp://10.1.1.1:554/?freq=490&msys=dvbt2\n"
                                   "#EXTINF:0,4. D\n"
                                   "http://@/?freq=490&msys=dvbt2\n",
                                   server);
        QCOMPARE(list.size(), 4);
        QCOMPARE(list[0].url.host(), u"192.0.2.5");
        QCOMPARE(list[0].url.scheme(), u"rtsp");
        QCOMPARE(list[0].tune->freq, 11494.0);
        QCOMPARE(list[1].url.host(), u"192.0.2.5");
        QCOMPARE(list[1].tune->msys, DeliverySystem::DvbT2);
        QCOMPARE(list[2].url.host(), u"10.1.1.1");
        QCOMPARE(list[3].type, M3uEntry::Type::Http);
        QCOMPARE(list[3].url.host(), u"192.0.2.5");
    }

    void attributesAndOddLines()
    {
        const auto list = parseM3u("\xEF\xBB\xBF#EXTM3U\n"
                                   "#EXTINF:-1 tvg-id=\"x\" tvg-name=\"A, B\",3. Foo, Bar\n"
                                   "#EXTVLCOPT:network-caching=1000\n"
                                   "rtsp://10.0.0.1/?freq=490&msys=dvbt2\n"
                                   "rtsp://10.0.0.1/?freq=498&msys=dvbt2\n"
                                   "#EXTINF:0,Radio without number\n"
                                   "rtsp://10.0.0.1/?freq=bad\n");
        QCOMPARE(list.size(), 3);
        QCOMPARE(list[0].lcn, 3);
        QCOMPARE(list[0].name, u"Foo, Bar");
        QVERIFY(list[1].name.isEmpty());
        QVERIFY(!list[1].lcn);
        QCOMPARE(list[1].tune->freq, 498.0);
        QVERIFY(!list[2].lcn);
        QCOMPARE(list[2].name, u"Radio without number");
        QVERIFY(!list[2].tune);
    }

    void latin1Detection()
    {
        const auto list = parseM3u("#EXTINF:0,1. M\xDCNCHEN\nrtp://239.1.1.1:1234\n");
        QCOMPARE(list.size(), 1);
        QCOMPARE(list[0].name, u"M\u00dcNCHEN");
    }
};

QTEST_GUILESS_MAIN(TestM3u)
#include "tst_m3u.moc"
