// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "fakeserver.h"
#include "testutil.h"

#include <satip/discovery.h>

#include <QNetworkInterface>
#include <QRegularExpression>
#include <QSignalSpy>

using namespace satip;

namespace {

QString loopbackName()
{
    for (const QNetworkInterface &i : QNetworkInterface::allInterfaces()) {
        if (i.flags().testFlag(QNetworkInterface::IsLoopBack))
            return i.name();
    }
    return {};
}

Discovery::Options localOptions(quint16 port)
{
    Discovery::Options o;
    o.searchAddress = QHostAddress::LocalHost;
    o.searchPort = port;
    o.listenForNotify = false;
    o.includeLoopback = true;
    o.interfaces = {loopbackName()};
    return o;
}

}

class TestDiscovery : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(!loopbackName().isEmpty());
        qRegisterMetaType<satip::ServerInfo>();
        qRegisterMetaType<satip::Error>();
    }

    // Like the first start on macOS, where sends fail until the user allows
    // local network access: the search is tried again every two seconds,
    // with fresh sockets each time, and after 30 s every 30 s.
    void failedSearchIsRetried()
    {
#ifdef Q_OS_WIN
        QSKIP("Windows sends to port 0, so the send can't be made to fail");
#endif
        Discovery::Options o = localOptions(1900);
        o.searchPort = 0; // Linux and macOS refuse to send to port 0
        QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("search could not be sent, trying again every 2 s")));
        Discovery discovery(o);
        discovery.start();
        QTest::qWait(4500);
    }

    // The first searches get no answer (on macOS: dropped while the local
    // network prompt is open). Searching goes on until a server answers.
    void searchesUntilAServerAnswers_data()
    {
        QTest::addColumn<int>("delay");
        QTest::newRow("quick") << 0;
        // The next search is planned before the server is known.
        QTest::newRow("slow description") << 300;
    }

    void searchesUntilAServerAnswers()
    {
        QFETCH(int, delay);
        FakeHttpServer http;
        http.setHandler("/desc.xml", [delay](QTcpSocket *socket, const QByteArray &) {
            QTimer::singleShot(delay, socket, [socket] {
                FakeHttpServer::writeResponse(socket, 200, "text/xml", readTestFile("satpi/desc-dvbt.xml"));
            });
        });
        FakeSsdpResponder ssdp;
        ssdp.location = http.baseUrl() + "/desc.xml";
        ssdp.answer = false;

        Discovery discovery(localOptions(ssdp.port()));
        QSignalSpy added(&discovery, &Discovery::serverAdded);
        discovery.start();
        // Three copies at once, again after 2 s.
        QTRY_VERIFY_WITH_TIMEOUT(ssdp.searchesReceived() >= 6, 4000);
        QVERIFY(added.isEmpty());

        ssdp.answer = true;
        QVERIFY(added.wait(6000));

        // Found: three more rounds for answers that got lost, two seconds
        // apart, then back to the slow schedule.
        QTest::qWait(200); // the rest of the three copies
        const int searches = ssdp.searchesReceived();
        QTest::qWait(7000);
        QCOMPARE(ssdp.searchesReceived(), searches + 9);
        QTest::qWait(3000);
        QCOMPARE(ssdp.searchesReceived(), searches + 9);
    }

    void searchFindsServer()
    {
        FakeHttpServer http;
        http.setFile("/desc.xml", readTestFile("satpi/desc-dvbt.xml"));
        FakeSsdpResponder ssdp;
        ssdp.location = http.baseUrl() + "/desc.xml";

        Discovery discovery(localOptions(ssdp.port()));
        QSignalSpy added(&discovery, &Discovery::serverAdded);
        discovery.start();
        QVERIFY(added.wait(3000));

        const auto info = added.first().first().value<ServerInfo>();
        QCOMPARE(info.uuid, QString::fromLatin1(ssdp.uuid));
        QCOMPARE(info.location, QUrl(QString::fromLatin1(ssdp.location)));
        QCOMPARE(info.description.capabilities.size(), 3);
        QCOMPARE(info.bootId, 1u);
        QVERIFY(!info.manual);
        QCOMPARE(info.serverHeader, u"Linux/1.0 UPnP/1.1 Fake/1.0");

        // Three searches, three answers, one server and one description fetch.
        QTest::qWait(300);
        QCOMPARE(ssdp.searchesReceived(), 3);
        QCOMPARE(added.size(), 1);
        QCOMPARE(http.requests("/desc.xml"), 1);
        QCOMPARE(discovery.servers().size(), 1);
        QVERIFY(discovery.server(info.uuid));
        QVERIFY(discovery.server(QStringLiteral("127.0.0.1")));
    }

    void restartRefetches()
    {
        FakeHttpServer http;
        http.setFile("/desc.xml", readTestFile("satpi/desc-dvbt.xml"));
        FakeSsdpResponder ssdp;
        ssdp.location = http.baseUrl() + "/desc.xml";

        Discovery discovery(localOptions(ssdp.port()));
        QSignalSpy added(&discovery, &Discovery::serverAdded);
        QSignalSpy changed(&discovery, &Discovery::serverChanged);
        discovery.start();
        QVERIFY(added.wait(3000));
        QTest::qWait(200);

        ssdp.bootId = 2;
        http.setFile("/desc.xml", readTestFile("satpi/desc-dvbs.xml"));
        discovery.searchNow();
        QVERIFY(changed.wait(3000));
        const auto info = changed.last().first().value<ServerInfo>();
        QCOMPARE(info.bootId, 2u);
        QCOMPARE(info.description.capabilities, QList<Capability>({{DeliverySystem::DvbS2, 8}}));
        QCOMPARE(http.requests("/desc.xml"), 2);
    }

    void expires()
    {
        FakeHttpServer http;
        http.setFile("/desc.xml", readTestFile("satpi/desc-dvbt.xml"));
        FakeSsdpResponder ssdp;
        ssdp.location = http.baseUrl() + "/desc.xml";
        ssdp.maxAge = 1;

        Discovery discovery(localOptions(ssdp.port()));
        QSignalSpy added(&discovery, &Discovery::serverAdded);
        QSignalSpy removed(&discovery, &Discovery::serverRemoved);
        discovery.start();
        QVERIFY(added.wait(3000));
        QVERIFY(removed.wait(4000));
        QCOMPARE(removed.first().first().toString(), QString::fromLatin1(ssdp.uuid));
        QVERIFY(discovery.servers().isEmpty());
    }

    void manualServer()
    {
        FakeHttpServer http;
        http.setFile("/desc.xml", readTestFile("satpi/desc-dvbs.xml"));

        Discovery discovery(localOptions(1));
        QSignalSpy added(&discovery, &Discovery::serverAdded);
        QSignalSpy manualAdded(&discovery, &Discovery::manualServerAdded);
        discovery.addManualServer(QStringLiteral("127.0.0.1:%1").arg(http.port()));
        QVERIFY(added.wait(3000));
        QCOMPARE(manualAdded.size(), 1);
        QCOMPARE(manualAdded.first().first().toString(), QStringLiteral("127.0.0.1:%1").arg(http.port()));
        const auto info = added.first().first().value<ServerInfo>();
        QVERIFY(info.manual);
        QVERIFY(!info.expires.isValid());
        QCOMPARE(info.uuid, u"53617450-495f-5365-7276-0000000000bb");
        QCOMPARE(info.host(), u"127.0.0.1");
        QCOMPARE(discovery.server(QStringLiteral("127.0.0.1"))->uuid, info.uuid);

        QSignalSpy removed(&discovery, &Discovery::serverRemoved);
        discovery.removeManualServer(info.uuid);
        QCOMPARE(removed.size(), 1);
    }

    void manualServerFullUrl()
    {
        FakeHttpServer http;
        http.setFile("/other/description.xml", readTestFile("satpi/desc-dvbt.xml"));
        Discovery discovery(localOptions(1));
        QSignalSpy added(&discovery, &Discovery::serverAdded);
        discovery.addManualServer(QString::fromLatin1(http.baseUrl() + "/other/description.xml"));
        QVERIFY(added.wait(3000));
        // Relative URLs resolve against where the description came from.
        QCOMPARE(added.first().first().value<ServerInfo>().description.m3uUrl,
                 QUrl(QString::fromLatin1(http.baseUrl() + "/channellist.m3u")));
    }

    void manualServerFails()
    {
        FakeHttpServer http;
        http.setFile("/desc.xml", "<html>not a description</html>", "text/html");
        Discovery discovery(localOptions(1));
        QSignalSpy failed(&discovery, &Discovery::manualServerFailed);

        discovery.addManualServer(QStringLiteral("127.0.0.1:%1").arg(http.port()));
        QVERIFY(failed.wait(3000));
        QCOMPARE(failed.first().at(1).value<Error>().kind, Error::Kind::Protocol);

        // Nothing listens on port 1. A port freed by a test server would not do:
        // the OS hands it out as the next source port and the client connects
        // to itself.
        discovery.addManualServer(QStringLiteral("127.0.0.1:1"));
        QVERIFY(failed.wait(6000));
        // Qt 6.9 reports a refused loopback connection only as a timeout.
        const auto kind = failed.last().at(1).value<Error>().kind;
        QVERIFY(kind == Error::Kind::Network || kind == Error::Kind::Timeout);

        discovery.addManualServer(QStringLiteral("http://"));
        QCOMPARE(failed.size(), 3);
    }
};

QTEST_GUILESS_MAIN(TestDiscovery)
#include "tst_discovery.moc"
