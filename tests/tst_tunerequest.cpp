// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/tunerequest.h>

#include <QLocale>
#include <QTest>

using namespace satip;

class TestTuneRequest : public QObject
{
    Q_OBJECT

private slots:
    void exactRoundTrip_data()
    {
        QTest::addColumn<QString>("query");
        // Spec 3.5.11 URI examples.
        QTest::newRow("3.5.11 dvbs") << "src=1&freq=12402&pol=v&ro=0.35&msys=dvbs&mtype=qpsk&plts=off&sr=27500&fec=34&pids=0,16,50,104,166,1707";
        QTest::newRow("3.5.11 no src") << "freq=12402&pol=v&ro=0.35&msys=dvbs&mtype=qpsk&plts=off&sr=27500&fec=34&pids=0,16,50,104,166,1707";
        QTest::newRow("3.5.11 add/del") << "addpids=17,51&delpids=166,1707";
        // Appendix A1.3 and B.
        QTest::newRow("A1.3") << "src=1&freq=10744&pol=h&ro=0.35&msys=dvbs&mtype=qpsk&plts=off&sr=22000&fec=56&pids=0,400,401,402";
        QTest::newRow("B fe") << "src=1&fe=1&freq=10744&pol=h&ro=0.35&msys=dvbs&mtype=qpsk&plts=off&sr=22000&fec=56&pids=0,400,401,402";
        // Appendix C and D.
        QTest::newRow("C dvbt") << "freq=754&bw=8&msys=dvbt&tmode=2k&mtype=64qam&gi=132&fec=23&pids=0,16,50,201,301";
        QTest::newRow("D dvbc") << "freq=623.25&msys=dvbc&mtype=256qam&sr=6900&specinv=0&pids=0,16,50,201,301";
        QTest::newRow("D dvbc2") << "freq=793.982&bw=8&msys=dvbc2&c2tft=0&ds=0&plp=0&pids=0,16,100,308,256";
        // From SatPI channel lists.
        QTest::newRow("satpi dvbt2") << "freq=490&bw=8&msys=dvbt2&plp=0&pids=0,17,18,4368,4369,4370,4371,4373,4372";
        QTest::newRow("satpi dvbs2") << "src=1&freq=11494&pol=h&ro=0.35&msys=dvbs2&mtype=8psk&plts=on&sr=22000&fec=23&pids=0,17,18,5100,5101,5102,5104";
        QTest::newRow("t2 all fields") << "freq=191.5&bw=1.712&msys=dvbt2&tmode=32k&mtype=256qam&gi=19256&fec=35&plp=1&t2id=8&sm=1&pids=all";
        QTest::newRow("pids none") << "freq=11361.75&pids=none";
    }

    void exactRoundTrip()
    {
        QFETCH(QString, query);
        QString error;
        const auto r = TuneRequest::fromQuery(query, &error);
        QVERIFY2(r, qPrintable(error));
        QCOMPARE(r->toQuery(), query);
    }

    void fields()
    {
        const auto r = TuneRequest::fromQuery(
            u"src=1&fe=1&freq=12720&pol=v&msys=dvbs2&mtype=8psk&ro=0.35&plts=on&sr=30000&fec=910&pids=0,16,50,104,166,1707");
        QVERIFY(r);
        QCOMPARE(r->src, 1);
        QCOMPARE(r->fe, 1);
        QCOMPARE(r->freq, 12720.0);
        QCOMPARE(r->pol, Polarization::Vertical);
        QCOMPARE(r->msys, DeliverySystem::DvbS2);
        QCOMPARE(r->mtype, Modulation::Psk8);
        QCOMPARE(r->ro, RollOff::R035);
        QCOMPARE(r->plts, true);
        QCOMPARE(r->sr, 30000);
        QCOMPARE(r->fec, Fec::F910);
        QCOMPARE(r->pids, PidList::of({0, 16, 50, 104, 166, 1707}));
        // Written back in the canonical order.
        QCOMPARE(r->toQuery(),
                 u"src=1&fe=1&freq=12720&pol=v&ro=0.35&msys=dvbs2&mtype=8psk&plts=on&sr=30000&fec=910&pids=0,16,50,104,166,1707");
    }

    void dvbsDefaults()
    {
        // Appendix A M3U example: DVB-S without ro and plts.
        const auto r = TuneRequest::fromQuery(u"src=1&freq=11597&pol=v&msys=dvbs&mtype=qpsk&sr=22000&fec=56&pids=0,16,17,92,163,1858");
        QVERIFY(r);
        QCOMPARE(r->toQuery(), u"src=1&freq=11597&pol=v&ro=0.35&msys=dvbs&mtype=qpsk&plts=off&sr=22000&fec=56&pids=0,16,17,92,163,1858");

        TuneRequest wrong = *r;
        wrong.ro = RollOff::R025;
        wrong.mtype = Modulation::Psk8;
        wrong.plts = true;
        QCOMPARE(wrong.toQuery(), r->toQuery());
    }

    void builtRoundTrip()
    {
        TuneRequest r;
        r.src = 2;
        r.freq = 11361.75;
        r.pol = Polarization::CircularLeft;
        r.msys = DeliverySystem::DvbS2;
        r.ro = RollOff::R020;
        r.mtype = Modulation::Psk8;
        r.plts = false;
        r.sr = 22000;
        r.fec = Fec::F35;
        r.pids = PidList::all();
        const auto back = TuneRequest::fromQuery(r.toQuery());
        QVERIFY(back);
        QCOMPARE(*back, r);
        QCOMPARE(r.toQuery(), u"src=2&freq=11361.75&pol=l&ro=0.20&msys=dvbs2&mtype=8psk&plts=off&sr=22000&fec=35&pids=all");
    }

    void numberFormatIgnoresLocale()
    {
        const QLocale saved;
        QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
        TuneRequest r;
        r.freq = 11361.75;
        r.bw = 1.712;
        const QString q = r.toQuery();
        QLocale::setDefault(saved);
        QCOMPARE(q, u"freq=11361.75&bw=1.712");
        QCOMPARE(formatQueryNumber(490.0), u"490");
        QCOMPARE(formatQueryNumber(10744.5), u"10744.5");
    }

    void lenientInput()
    {
        const auto r = TuneRequest::fromQuery(u"?MSYS=DVBS2&pol=H&freq=12188&ro=0.2&pids=0%2C17");
        QVERIFY(r);
        QCOMPARE(r->msys, DeliverySystem::DvbS2);
        QCOMPARE(r->pol, Polarization::Horizontal);
        QCOMPARE(r->ro, RollOff::R020);
        QCOMPARE(r->pids, PidList::of({0, 17}));
    }

    void unknownAttributesKept()
    {
        const auto r = TuneRequest::fromQuery(u"freq=490&x_pmt=100&msys=dvbt2");
        QVERIFY(r);
        QCOMPARE(r->unknown.size(), 1);
        QCOMPARE(r->toQuery(), u"freq=490&msys=dvbt2&x_pmt=100");
    }

    void invalid_data()
    {
        QTest::addColumn<QString>("query");
        QTest::newRow("pid too big") << "pids=0,16,8192";
        QTest::newRow("bad msys") << "msys=atsc";
        QTest::newRow("src zero") << "src=0";
        QTest::newRow("bad fec") << "fec=11";
        QTest::newRow("negative freq") << "freq=-5";
        QTest::newRow("duplicate") << "freq=490&freq=498";
        QTest::newRow("empty addpids") << "addpids=";
        QTest::newRow("plts yes") << "plts=yes";
    }

    void invalid()
    {
        QFETCH(QString, query);
        QString error;
        QVERIFY(!TuneRequest::fromQuery(query, &error));
        QVERIFY(!error.isEmpty());
    }

    void validate()
    {
        auto r = TuneRequest::fromQuery(u"pids=0,16&addpids=17");
        QVERIFY(r);
        QVERIFY(!r->validate().isEmpty());
        r = TuneRequest::fromQuery(u"addpids=17&delpids=16");
        QVERIFY(r);
        QVERIFY(r->validate().isEmpty());
        TuneRequest built;
        built.pids = PidList::of({9000});
        QVERIFY(!built.validate().isEmpty());
    }

    void enumNames()
    {
        QCOMPARE(toQueryValue(GuardInterval::G19_128), u"19128");
        QCOMPARE(toQueryValue(TransmissionMode::T16k), u"16k");
        QCOMPARE(parseModulation(u"256QAM"), Modulation::Qam256);
        QCOMPARE(parseRollOff(u"25"), RollOff::R025);
        QVERIFY(!parseFec(u"auto"));
    }
};

QTEST_GUILESS_MAIN(TestTuneRequest)
#include "tst_tunerequest.moc"
