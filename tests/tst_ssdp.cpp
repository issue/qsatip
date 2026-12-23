// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "testutil.h"

#include <satip/ssdp.h>

using namespace satip;

class TestSsdp : public QObject
{
    Q_OBJECT

private slots:
    void notifyAlive()
    {
        // Spec 3.3.2, third of the three announcements.
        const auto msg = parseSsdpMessage(crlf("NOTIFY * HTTP/1.1\n"
                                               "HOST: 239.255.255.250:1900\n"
                                               "CACHE-CONTROL: max-age=1800\n"
                                               "LOCATION: http://192.168.178.21/desc.xml\n"
                                               "NT: urn:ses-com:device:SatIPServer:1\n"
                                               "NTS: ssdp:alive\n"
                                               "SERVER: Linux/1.0 UPnP/1.1 IDL4K/1.0\n"
                                               "USN: uuid:50c958a8-e839-4b96-b7ae-8f9d989e136c::urn:ses-com:device:SatIPServer:1\n"
                                               "BOOTID.UPNP.ORG: 2318\n"
                                               "CONFIGID.UPNP.ORG: 0\n"
                                               "DEVICEID.SES.COM: 1\n"
                                               "\n"));
        QVERIFY(msg);
        QCOMPARE(msg->kind, SsdpMessage::Kind::Notify);
        QCOMPARE(msg->notifyType, SsdpMessage::NotifyType::Alive);
        QVERIFY(msg->isSatIpServer());
        QCOMPARE(msg->uuid, u"50c958a8-e839-4b96-b7ae-8f9d989e136c");
        QCOMPARE(msg->location, u"http://192.168.178.21/desc.xml");
        QCOMPARE(msg->maxAge, 1800);
        QCOMPARE(msg->bootId, 2318u);
        QCOMPARE(msg->configId, 0u);
        QCOMPARE(msg->deviceId, 1);
        QCOMPARE(msg->server, u"Linux/1.0 UPnP/1.1 IDL4K/1.0");
    }

    void rootDeviceIsNotServer()
    {
        const auto msg = parseSsdpMessage(crlf("NOTIFY * HTTP/1.1\n"
                                               "NT: upnp:rootdevice\n"
                                               "NTS: ssdp:alive\n"
                                               "USN: uuid:50c958a8-e839-4b96-b7ae-8f9d989e136c::upnp:rootdevice\n"
                                               "\n"));
        QVERIFY(msg);
        QVERIFY(!msg->isSatIpServer());
        QCOMPARE(msg->uuid, u"50c958a8-e839-4b96-b7ae-8f9d989e136c");
    }

    void byebye()
    {
        // Spec 3.3.3: no CACHE-CONTROL, LOCATION or DEVICEID.
        const auto msg = parseSsdpMessage(crlf("NOTIFY * HTTP/1.1\n"
                                               "HOST: 239.255.255.250:1900\n"
                                               "NT: urn:ses-com:device:SatIPServer:1\n"
                                               "NTS: ssdp:byebye\n"
                                               "USN: uuid:5a0c857b-add1-42d0-8673-b5ca60df4a63::urn:ses-com:device:SatIPServer:1\n"
                                               "BOOTID.UPNP.ORG: 2\n"
                                               "CONFIGID.UPNP.ORG: 0\n"
                                               "\n"));
        QVERIFY(msg);
        QCOMPARE(msg->notifyType, SsdpMessage::NotifyType::ByeBye);
        QVERIFY(msg->isSatIpServer());
        QCOMPARE(msg->maxAge, -1);
        QVERIFY(msg->location.isEmpty());
        QVERIFY(!msg->deviceId);
    }

    void update()
    {
        const auto msg = parseSsdpMessage(crlf("NOTIFY * HTTP/1.1\n"
                                               "NT: urn:ses-com:device:SatIPServer:1\n"
                                               "NTS: ssdp:update\n"
                                               "USN: uuid:5a0c857b-add1-42d0-8673-b5ca60df4a63::urn:ses-com:device:SatIPServer:1\n"
                                               "BOOTID.UPNP.ORG: 7\n"
                                               "NEXTBOOTID.UPNP.ORG: 8\n"
                                               "\n"));
        QVERIFY(msg);
        QCOMPARE(msg->notifyType, SsdpMessage::NotifyType::Update);
        QCOMPARE(msg->bootId, 7u);
        QCOMPARE(msg->nextBootId, 8u);
    }

    void searchResponseSpec()
    {
        // Spec 3.3.4, with "USN:" and no space as in the syntax example.
        const auto msg = parseSsdpMessage(crlf("HTTP/1.1 200 OK\n"
                                               "CACHE-CONTROL: max-age=1800\n"
                                               "DATE: Sat Jan 1 00:01:50 2000\n"
                                               "EXT:\n"
                                               "LOCATION: http://192.168.178.21/desc.xml\n"
                                               "SERVER: Linux/1.0 UPnP/1.1 IDL4K/1.0\n"
                                               "ST: urn:ses-com:device:SatIPServer:1\n"
                                               "USN:uuid:50c958a8-e839-4b96-b7ae-8f9d989e136c::urn:ses-com:device:SatIPServer:1\n"
                                               "BOOTID.UPNP.ORG: 2399\n"
                                               "CONFIGID.UPNP.ORG: 0\n"
                                               "\n"));
        QVERIFY(msg);
        QCOMPARE(msg->kind, SsdpMessage::Kind::SearchResponse);
        QVERIFY(msg->isSatIpServer());
        QCOMPARE(msg->uuid, u"50c958a8-e839-4b96-b7ae-8f9d989e136c");
        QCOMPARE(msg->bootId, 2399u);
        QCOMPARE(msg->header("ext"), QByteArray());
    }

    void searchResponseSatPi()
    {
        const auto msg = parseSsdpMessage(readTestFile("satpi/msearch-reply-dvbt.bin"));
        QVERIFY(msg);
        QCOMPARE(msg->kind, SsdpMessage::Kind::SearchResponse);
        QVERIFY(msg->isSatIpServer());
        QCOMPARE(msg->uuid, u"53617450-495f-5365-7276-0000000000aa");
        QCOMPARE(msg->location, u"http://192.0.2.82:8875/desc.xml");
        QCOMPARE(msg->bootId, 138u);
        QCOMPARE(msg->maxAge, 1800);
        QVERIFY(msg->server.contains(u"SatPI"));

        const auto sat = parseSsdpMessage(readTestFile("satpi/msearch-reply-dvbs.bin"));
        QVERIFY(sat);
        QCOMPARE(sat->uuid, u"53617450-495f-5365-7276-0000000000bb");
        QCOMPARE(sat->bootId, 12u);
    }

    void serverToServerSearch()
    {
        // Spec 3.3.3: another server's M-SEARCH reaches the client's socket too.
        const auto msg = parseSsdpMessage(crlf("M-SEARCH * HTTP/1.1\n"
                                               "HOST: 192.168.178.21:1900\n"
                                               "MAN: \"ssdp:discover\"\n"
                                               "ST: urn:ses-com:device:SatIPServer:1\n"
                                               "DEVICEID.SES.COM: 1\n"
                                               "\n"));
        QVERIFY(msg);
        QCOMPARE(msg->kind, SsdpMessage::Kind::SearchRequest);
        QCOMPARE(msg->deviceId, 1);
    }

    void lenient()
    {
        const auto msg = parseSsdpMessage("HTTP/1.1 200 OK\n"
                                          "cache-control: no-cache, max-age = 120\n"
                                          "st:urn:ses-com:device:SatIPServer:1\n"
                                          "usn:UUID:ABCDEF\n"
                                          "\n");
        QVERIFY(msg);
        QCOMPARE(msg->maxAge, 120);
        QVERIFY(msg->isSatIpServer());
        QCOMPARE(msg->uuid, u"abcdef");
    }

    void rejected()
    {
        QVERIFY(!parseSsdpMessage("HTTP/1.1 404 Not Found\r\n\r\n"));
        QVERIFY(!parseSsdpMessage("GET / HTTP/1.1\r\n\r\n"));
        QVERIFY(!parseSsdpMessage(""));
        QVERIFY(!parseSsdpMessage("\xff\xfe"));
    }

    void searchRequest()
    {
        const QByteArray req = buildSearchRequest(2, "Test/1.0 UPnP/1.1 satip/0.1");
        QVERIFY(req.startsWith("M-SEARCH * HTTP/1.1\r\n"));
        QVERIFY(req.contains("\r\nMX: 2\r\n"));
        QVERIFY(req.contains("\r\nST: urn:ses-com:device:SatIPServer:1\r\n"));
        QVERIFY(req.contains("\r\nMAN: \"ssdp:discover\"\r\n"));
        QVERIFY(req.contains("\r\nUSER-AGENT: Test/1.0 UPnP/1.1 satip/0.1\r\n"));
        QVERIFY(req.endsWith("\r\n\r\n"));

        const auto parsed = parseSsdpMessage(req);
        QVERIFY(parsed);
        QCOMPARE(parsed->kind, SsdpMessage::Kind::SearchRequest);
        QVERIFY(parsed->isSatIpServer());
    }
};

QTEST_GUILESS_MAIN(TestSsdp)
#include "tst_ssdp.moc"
