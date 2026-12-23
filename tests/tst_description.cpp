// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "testutil.h"

#include <satip/serverdescription.h>

using namespace satip;
using namespace Qt::StringLiterals;

class TestDescription : public QObject
{
    Q_OBJECT

private slots:
    void specExample()
    {
        const QUrl base(QStringLiteral("http://192.168.178.21/desc.xml"));
        QString error;
        const auto d = parseServerDescription(readTestFile("spec/desc.xml"), base, &error);
        QVERIFY2(d, qPrintable(error));
        QCOMPARE(d->configId, 0);
        QCOMPARE(d->deviceType, u"urn:ses-com:device:SatIPServer:1");
        QCOMPARE(d->friendlyName, u"SATIPBOX");
        QCOMPARE(d->manufacturer, u"Manufacturer");
        QCOMPARE(d->manufacturerUrl, QUrl(u"http://www.manufacturer.com"_s));
        QCOMPARE(d->modelName, u"SATIPBOX");
        QCOMPARE(d->modelNumber, u"1.0");
        QCOMPARE(d->serialNumber, u"1S81A31231000007");
        QCOMPARE(d->uuid, u"50c958a8-e839-4b96-b7ae-8f9d989e136c");
        QCOMPARE(d->icons.size(), 4);
        QCOMPARE(d->icons[0].mimeType, u"image/png");
        QCOMPARE(d->icons[0].width, 48);
        QCOMPARE(d->icons[0].url, QUrl(u"http://192.168.178.21/icons/sm.png"_s));
        QCOMPARE(d->icons[3].url, QUrl(u"http://192.168.178.21/icons/lr.jpg"_s));
        QCOMPARE(d->presentationUrl, QUrl(u"http://192.168.178.21/index.htm"_s));
        QCOMPARE(d->capabilitiesText, u"DVBS2-8,DVBT-4");
        const QList<Capability> caps{{DeliverySystem::DvbS2, 8}, {DeliverySystem::DvbT, 4}};
        QCOMPARE(d->capabilities, caps);
        QCOMPARE(d->frontendCount(), 12);
        QCOMPARE(d->m3uUrl, QUrl(u"http://192.168.178.21/channellist.m3u"_s));
    }

    void satPiTerrestrial()
    {
        const QUrl base(QStringLiteral("http://192.0.2.82:8875/desc.xml"));
        const auto d = parseServerDescription(readTestFile("satpi/desc-dvbt.xml"), base);
        QVERIFY(d);
        QCOMPARE(d->manufacturer, u"Marc Postema");
        QCOMPARE(d->uuid, u"53617450-495f-5365-7276-0000000000aa");
        const QList<Capability> caps{{DeliverySystem::DvbT, 1}, {DeliverySystem::DvbT2, 1}, {DeliverySystem::DvbC, 1}};
        QCOMPARE(d->capabilities, caps);
        QCOMPARE(d->m3uUrl, QUrl(u"http://192.0.2.82:8875/channellist.m3u"_s));
        QCOMPARE(d->presentationUrl, QUrl(u"http://192.0.2.82:8875/"_s));
        QCOMPARE(d->icons.size(), 4);
        QCOMPARE(d->icons[1].url, QUrl(u"http://192.0.2.82:8875/assets/images/icons/lr.png"_s));
    }

    void satPiSatellite()
    {
        const QUrl base(QStringLiteral("http://192.0.2.73:8875/desc.xml"));
        const auto d = parseServerDescription(readTestFile("satpi/desc-dvbs.xml"), base);
        QVERIFY(d);
        QCOMPARE(d->capabilities, QList<Capability>({{DeliverySystem::DvbS2, 8}}));
        QCOMPARE(d->m3uUrl, QUrl(u"http://192.0.2.73:8875/channellist_de.m3u"_s));
    }

    void absoluteM3uUrl()
    {
        const QByteArray xml = "<?xml version=\"1.0\"?>"
                               "<root xmlns=\"urn:schemas-upnp-org:device-1-0\"><device>"
                               "<UDN>uuid:1</UDN>"
                               "<satip:X_SATIPM3U xmlns:satip=\"urn:ses-com:satip\">http://www.example.com/channellist.m3u</satip:X_SATIPM3U>"
                               "<deviceList><device><friendlyName>embedded</friendlyName></device></deviceList>"
                               "</device></root>";
        const auto d = parseServerDescription(xml, QUrl(u"http://10.0.0.1:8080/desc.xml"_s));
        QVERIFY(d);
        QCOMPARE(d->m3uUrl, QUrl(u"http://www.example.com/channellist.m3u"_s));
        QVERIFY(d->friendlyName.isEmpty());
        QVERIFY(d->capabilities.isEmpty());
        QCOMPARE(d->configId, -1);
    }

    void broken()
    {
        QString error;
        QVERIFY(!parseServerDescription("<root><device><friendlyName>x</root>", {}, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!parseServerDescription("<root></root>", {}, &error));
        QVERIFY(!parseServerDescription("not xml", {}, &error));
    }

    void satIpCap()
    {
        const QList<Capability> caps = parseSatIpCap(u" DVBS2-8, dvbt2-2,FOO-1,DVBC-x,DVBC2-1,DVBT");
        const QList<Capability> expected{{DeliverySystem::DvbS2, 8}, {DeliverySystem::DvbT2, 2}, {DeliverySystem::DvbC2, 1}};
        QCOMPARE(caps, expected);
        QVERIFY(parseSatIpCap(u"").isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestDescription)
#include "tst_description.moc"
