// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "fakeair.h"
#include "signalfinder.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using Phase = SignalFinder::Phase;

// A dish that is turned by changing what the fake server has on air.
class TestSignalFinder : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    std::unique_ptr<FakeRtspServer> m_server;
    std::unique_ptr<FakeAir> m_air;
    std::unique_ptr<SignalFinder> m_finder;

    void writeTable(const QString &name, const QByteArray &data)
    {
        QFile f(m_dir.filePath(u"dvb-s/"_s + name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }

    static FakeMux astra(int level = 200)
    {
        FakeMux m{11493.75, u"dvbs2"_s, 0x3fb, 1, {{0x283d, "Das Erste HD", 0x19, 0}}, {}};
        m.orbital = 192;
        m.level = level;
        return m;
    }

    static FakeMux hotbird()
    {
        FakeMux m{10971, u"dvbs"_s, 0x0c8, 318, {{0x1b7a, "Rai 1", 0x01, 0}}, {}};
        m.orbital = 130;
        return m;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(QDir(m_dir.path()).mkpath(u"dvb-s"_s));
        writeTable(u"Astra-1M-19.2E"_s, "[A]\n\tDELIVERY_SYSTEM = DVBS\n\tFREQUENCY = 10714250\n\tPOLARIZATION = VERTICAL\n"
                                        "\tSYMBOL_RATE = 22000000\n\tINNER_FEC = 5/6\n"
                                        "[B]\n\tDELIVERY_SYSTEM = DVBS2\n\tFREQUENCY = 11493750\n\tPOLARIZATION = HORIZONTAL\n"
                                        "\tSYMBOL_RATE = 22000000\n\tINNER_FEC = 2/3\n\tMODULATION = PSK/8\n");
        writeTable(u"Hotbird-13.0E"_s, "[H]\n\tDELIVERY_SYSTEM = DVBS\n\tFREQUENCY = 10971000\n\tPOLARIZATION = HORIZONTAL\n"
                                       "\tSYMBOL_RATE = 29700000\n\tINNER_FEC = 2/3\n");
    }

    void init()
    {
        m_server = std::make_unique<FakeRtspServer>();
        m_server->rtcpIntervalMs = 50;
        m_air = std::make_unique<FakeAir>(*m_server);
        m_finder = std::make_unique<SignalFinder>([this] { return ScanTables({m_dir.path()}); });
        m_finder->setServer(u"127.0.0.1"_s, m_server->port());
        m_finder->reconnectMs = 100;
        m_finder->checkLockMs = 400;
    }

    void cleanup()
    {
        m_finder.reset();
        m_air.reset();
        m_server.reset();
    }

    void names()
    {
        const auto list = m_finder->transponders(192);
        QCOMPARE(list.size(), 2);
        QCOMPARE(SignalFinder::transponderName(list[0], 192), u"11494 MHz, horizontal (Das Erste HD)"_s);
        QCOMPARE(SignalFinder::transponderName(list[1], 192), u"10714 MHz, vertical"_s);
        QCOMPARE(m_finder->satelliteName(192), u"Astra 19.2°E"_s);
        QCOMPARE(m_finder->satelliteName(1), u"0.1°E"_s);
        QVERIFY(!m_finder->start(1, 192, 2));
        QVERIFY(!m_finder->start(1, 50, 0));
        QCOMPARE(m_finder->phase(), Phase::Idle);
    }

    void turning()
    {
        QVERIFY(m_finder->start(1, 192, 0));
        QCOMPARE(m_finder->phase(), Phase::Waiting);
        QTRY_COMPARE(m_finder->phase(), Phase::Nothing);
        QVERIFY(!m_finder->reported());

        m_air->noise = 128;
        QTRY_COMPARE(m_finder->phase(), Phase::Signal);
        QCOMPARE(m_finder->best(), 50);

        // A lower level with a lock is better than noise.
        m_air->muxes << astra(102);
        QTRY_COMPARE(m_finder->phase(), Phase::Found);
        QCOMPARE(m_finder->best(), 40);
        m_air->muxes[0].level = 204;
        QTRY_COMPARE(m_finder->best(), 80);
        QVERIFY(m_finder->text().contains(u"best point"_s));
        m_air->muxes[0].level = 153;
        QTRY_COMPARE(m_finder->level(), 60);
        QCOMPARE(m_finder->best(), 80);
        QVERIFY(m_finder->text().contains(u"80 %"_s));

        m_air->muxes.clear();
        QTRY_COMPARE(m_finder->phase(), Phase::Past);
        QCOMPARE(m_finder->best(), 80);
        m_finder->resetBest();
        QCOMPARE(m_finder->phase(), Phase::Signal);

        m_finder->stop();
        QCOMPARE(m_finder->phase(), Phase::Idle);
        QTRY_COMPARE(m_server->count("TEARDOWN"), 1);
    }

    // The same frequency on a neighbour locks too; its NIT gives it away.
    void sameFrequencyElsewhere()
    {
        m_air->muxes << astra();
        m_air->muxes[0].orbital = 282;
        QVERIFY(m_finder->start(1, 192, 0));
        QTRY_COMPARE(m_finder->phase(), Phase::Other);
        QCOMPARE(m_finder->title(), u"This is 28.2°E"_s);
        QCOMPARE(m_finder->text(), u"19.2°E is further west."_s);
        QCOMPARE(m_finder->best(), 0);

        m_air->muxes.clear();
        QTRY_COMPARE(m_finder->phase(), Phase::Nothing);
        m_air->muxes << astra();
        m_air->changed();
        QTRY_COMPARE(m_finder->phase(), Phase::Found);
        QTest::qWait(300);
        QCOMPARE(m_finder->phase(), Phase::Found);
    }

    void whichSatellite()
    {
        m_air->muxes << hotbird();
        QVERIFY(m_finder->start(1, 192, 0));
        QTRY_COMPARE(m_finder->phase(), Phase::Nothing);
        m_finder->check();
        QCOMPARE(m_finder->phase(), Phase::Checking);
        QTRY_COMPARE_WITH_TIMEOUT(m_finder->phase(), Phase::Checked, 15000);
        QCOMPARE(m_finder->title(), u"This is Hotbird 13.0°E"_s);
        QCOMPARE(m_finder->text(), u"19.2°E is further east."_s);
        // Back on the transponder, and the answer stays until the dish moves.
        QTRY_COMPARE(m_server->lastQuery().contains("freq=11493.75"), true);
        QTest::qWait(300);
        QCOMPARE(m_finder->phase(), Phase::Checked);
        m_air->noise = 128;
        QTRY_COMPARE(m_finder->phase(), Phase::Signal);
    }

    void noSatellite()
    {
        QVERIFY(m_finder->start(1, 192, 0));
        QTRY_COMPARE(m_finder->phase(), Phase::Nothing);
        m_finder->checkResultMs = 2000;
        m_finder->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_finder->phase(), Phase::Checked, 15000);
        QCOMPARE(m_finder->title(), u"No known satellite here"_s);
        QTRY_COMPARE(m_finder->phase(), Phase::Nothing);
    }

    void busyAndLost()
    {
        m_air->muxes << astra();
        m_server->setupStatus = 503;
        m_finder->reconnectMs = 1500;
        QVERIFY(m_finder->start(1, 192, 0));
        QTRY_VERIFY_WITH_TIMEOUT(m_finder->text().contains(u"tuners"_s), 10000);
        m_server->setupStatus = 200;
        QTRY_COMPARE(m_finder->phase(), Phase::Found);

        // The server forgot the session: no reports any more.
        m_finder->silentMs = 500;
        QTest::qWait(200);
        m_server->dropSession();
        QTRY_COMPARE(m_finder->phase(), Phase::Waiting);
        QTRY_COMPARE(m_finder->phase(), Phase::Found);
    }

    void pause()
    {
        m_air->muxes << astra(204);
        QVERIFY(m_finder->start(1, 192, 0));
        QTRY_COMPARE(m_finder->phase(), Phase::Found);
        m_finder->setPaused(true);
        QTRY_COMPARE(m_server->count("TEARDOWN"), 1);
        QVERIFY(m_finder->running());
        m_air->muxes[0].level = 153;
        m_finder->setPaused(false);
        QTRY_COMPARE(m_finder->level(), 60);
        QCOMPARE(m_finder->best(), 80);
        // Another server ends it.
        m_finder->setServer(u"127.0.0.2"_s, 554);
        QVERIFY(!m_finder->running());
    }
};

QTEST_GUILESS_MAIN(TestSignalFinder)
#include "tst_signalfinder.moc"
