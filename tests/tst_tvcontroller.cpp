// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "channelmodel.h"
#include "fakeserver.h"
#include "player.h"
#include "tvcontroller.h"

#include <QDir>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

using namespace satip;
using namespace Qt::StringLiterals;

namespace {

const auto uuid = u"0f0f0f0f-1111-2222-3333-444444444444"_s;

// Packets of one PID, scrambled or not.
QByteArray packets(int count, char pid, bool scrambled)
{
    static int n = 0;
    QByteArray out;
    for (int i = 0; i < count; ++i) {
        QByteArray p(188, '\xff');
        p[0] = 0x47;
        p[1] = 0;
        p[2] = pid;
        p[3] = char((scrambled ? 0x90 : 0x10) | (n++ & 0x0f)); // the continuity counter
        out += p;
    }
    return out;
}

}

// Channel changes on one transponder, so on one connection: PID 100 plays,
// 101 brings nothing, 102 is encrypted.
class TestTvController : public QObject
{
    Q_OBJECT

    std::unique_ptr<FakeRtspServer> m_rtsp;
    std::unique_ptr<FakeHttpServer> m_http;
    std::unique_ptr<TvController> m_tv;

    // Plays the channel until its stream is ready.
    bool start(int channel)
    {
        QSignalSpy ready(m_tv.get(), &TvController::streamReady);
        m_tv->play(channel);
        return ready.wait(3000);
    }

private slots:
    void initTestCase()
    {
        // Settings and files of its own, apart from the app's.
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"qsatip-tests"_s);
        QCoreApplication::setApplicationName(u"tst_tvcontroller"_s);
    }

    void init()
    {
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).removeRecursively();
        QSettings settings;
        settings.clear();
        // Only the server of this test, whatever else the network has.
        settings.setValue(u"last/server"_s, uuid);
        settings.setValue(u"servers/useOthers"_s, false);

        m_rtsp = std::make_unique<FakeRtspServer>();
        m_rtsp->tsSource = [](const QByteArray &query, int count) {
            if (query.contains(",101"))
                return QByteArray();
            return query.contains(",102") ? packets(count, 102, true) : packets(count, 100, false);
        };
        m_rtsp->rtcpText = [](const QByteArray &query) {
            return query.contains(",101") ? QByteArray("ver=1.1;tuner=1,150,0,0,610,8,dvbc,,256qam,,6900,,,0;pids=0,101")
                                          : QByteArray("ver=1.1;tuner=1,200,1,15,610,8,dvbc,,256qam,,6900,,,0;pids=0,100");
        };
        m_http = std::make_unique<FakeHttpServer>();
        m_http->setFile("/desc.xml", "<root xmlns=\"urn:schemas-upnp-org:device-1-0\"><device>"
                                     "<deviceType>urn:ses-com:device:SatIPServer:1</deviceType><friendlyName>Test</friendlyName>"
                                     "<UDN>uuid:" + uuid.toLatin1() + "</UDN>"
                                     "<satip:X_SATIPCAP xmlns:satip=\"urn:ses-com:satip\">DVBC-1</satip:X_SATIPCAP>"
                                     "<satip:X_SATIPM3U xmlns:satip=\"urn:ses-com:satip\">/list.m3u</satip:X_SATIPM3U>"
                                     "</device></root>", "text/xml");
        QByteArray list = "#EXTM3U\n";
        for (const QByteArray pid : {"100", "101", "102"})
            list += "#EXTINF:0,Channel " + pid + "\nrtsp://127.0.0.1:" + QByteArray::number(m_rtsp->port()) + "/?freq=610"
                + "&msys=dvbc&mtype=256qam&sr=6900&pids=0," + pid + "\n";
        m_http->setFile("/list.m3u", list, "audio/x-mpegurl");

        m_tv = std::make_unique<TvController>();
        m_tv->addServer(QString::fromLatin1(m_http->baseUrl() + "/desc.xml"));
        QTRY_COMPARE(m_tv->channels()->totalCount(), 3);
    }

    void cleanup()
    {
        m_tv.reset();
        m_http.reset();
        m_rtsp.reset();
        QLoggingCategory::setFilterRules({});
    }

    // No picture after a channel change: it tunes again, with a new session.
    void noPictureAfterChange()
    {
        QVERIFY(start(0));
        m_tv->videoStarted();
        QVERIFY(start(1));
        QCOMPARE(m_rtsp->count("SETUP"), 1);
        QTRY_COMPARE_WITH_TIMEOUT(m_rtsp->count("SETUP"), 2, 16000);
        QVERIFY(m_rtsp->lastQuery().contains(",101"));

        // The next channel gets its own 12 s, also while the server takes its time.
        QTest::qWait(12500);
        QCOMPARE(m_rtsp->count("SETUP"), 2);
        m_rtsp->ignoreRequests = true;
        m_tv->play(0);
        QTest::qWait(2500);
        QVERIFY(m_tv->streaming()); // still the same session
    }

    // The HbbTV table is asked for on request, and from the start once it is known.
    void applications()
    {
        // A section in one packet.
        const auto packet = [](int pid, int tableId, int extension, QByteArray payload) {
            const int length = 5 + int(payload.size()) + 4;
            QByteArray s;
            for (int b : {tableId, 0xB0, length, extension >> 8, extension & 0xff, 0xC1, 0, 0})
                s += char(b);
            s += payload;
            const quint32 crc = si::crc32(s.constData(), s.size());
            for (int shift : {24, 16, 8, 0})
                s += char(crc >> shift);
            QByteArray p;
            for (int b : {0x47, 0x40 | (pid >> 8), pid & 0xff, 0x10, 0})
                p += char(b);
            return (p + s).leftJustified(188, '\xff');
        };
        const QByteArray url = "http://tv.example.org/";
        const QByteArray transport = QByteArray::fromHex("000301") + char(url.size()) + url + char(0);
        const QByteArray descriptors = QByteArray::fromHex("02") + char(transport.size()) + transport
            + QByteArray::fromHex("150a") + "index.html";
        const QByteArray apps = QByteArray::fromHex("00000011000a01f0") + char(descriptors.size()) + descriptors;
        const QByteArray tables = packet(0, 0x00, 1, QByteArray::fromHex("0007e064"))
            + packet(100, 0x02, 7, QByteArray::fromHex("e100f00005e0c8f0056f030010e1"));
        const QByteArray ait = packet(200, 0x74, 0x10, QByteArray::fromHex("f000f0") + char(apps.size()) + apps);
        m_rtsp->tsSource = [tables, ait, n = 0](const QByteArray &query, int) mutable {
            QByteArray out = query.contains(",200") ? tables + ait : tables;
            for (qsizetype i = 3; i < out.size(); i += 188)
                out[i] = char(0x10 | (n & 0x0f));
            ++n;
            return out;
        };
        QVERIFY(start(0));
        QTRY_VERIFY(m_tv->hasApplications());
        QVERIFY(!m_rtsp->lastQuery().contains("200"));
        QVERIFY(m_tv->applications().isEmpty());

        m_tv->requestApplications();
        QTRY_VERIFY(!m_tv->applications().isEmpty());
        QCOMPARE(m_rtsp->count("SETUP"), 1);
        QCOMPARE(m_tv->applications().value(u"sid"_s).toInt(), 7);
        const QVariantMap app = m_tv->applications().value(u"apps"_s).toList().value(0).toMap();
        QCOMPARE(app.value(u"url"_s).toString(), u"http://tv.example.org/index.html"_s);
        QCOMPARE(app.value(u"id"_s).toInt(), 10);
        QCOMPARE(m_tv->applications().value(u"start"_s), app.value(u"url"_s));

        m_tv->play(1);
        QVERIFY(!m_tv->hasApplications());
        QVERIFY(start(0));
        QTRY_VERIFY(m_rtsp->lastQuery().contains(",200"));
        QTRY_VERIFY(!m_tv->applications().isEmpty());
    }

    // A server without a free tuner is asked again until it has one.
    void busyServer()
    {
        m_rtsp->busySetups = 8; // more than the stream itself tries
        QSignalSpy ready(m_tv.get(), &TvController::streamReady);
        m_tv->play(0);
        QTRY_COMPARE_WITH_TIMEOUT(m_tv->message(), u"No free tuner. Trying again…"_s, 8000);
        QVERIFY(ready.wait(12000));
        QCOMPARE(m_rtsp->count("SETUP"), 9);

        // Not after the user stopped.
        m_rtsp->busySetups = 100;
        m_tv->stop();
        m_tv->play(0);
        QTRY_COMPARE_WITH_TIMEOUT(m_tv->message(), u"No free tuner. Trying again…"_s, 8000);
        m_tv->stop();
        const int count = m_rtsp->count("SETUP");
        QTest::qWait(4500);
        QCOMPARE(m_rtsp->count("SETUP"), count);
    }

    // The log says whether packets got lost on the network or were missing before.
    void damageInLog_data()
    {
        QTest::addColumn<bool>("network");
        QTest::addColumn<QString>("line");
        QTest::newRow("network") << true << u"damaged: [1-9]\\d* packets lost on the network, [1-9]\\d* gaps"_s;
        QTest::newRow("server") << false << u"damaged: 0 packets lost on the network, [1-9]\\d* gaps"_s;
    }

    void damageInLog()
    {
        QFETCH(const bool, network);
        QFETCH(const QString, line);
        QLoggingCategory::setFilterRules(u"qsatip.*.debug=true"_s); // the detailed log
        QVERIFY(start(0));
        QTest::qWait(4500);
        QTest::ignoreMessage(QtDebugMsg, QRegularExpression(line));
        if (network)
            m_rtsp->dropEvery = 40;
        else
            m_rtsp->tsSource = [](const QByteArray &, int count) { return packets(count + 1, 100, false).mid(188); };
        QTest::qWait(3500);
    }

    // Nothing is missing: nothing in the log.
    void noDamageInLog()
    {
        QLoggingCategory::setFilterRules(u"qsatip.*.debug=true"_s);
        QVERIFY(start(0));
        QStringList seen;
        static QStringList *lines = nullptr;
        lines = &seen;
        const auto before = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &text) {
            if (text.contains(u"damaged"))
                lines->append(text);
        });
        QTest::qWait(6000);
        qInstallMessageHandler(before);
        QCOMPARE(seen, QStringList());
    }

    // Asked once, then remembered. Sorting by hand goes back to the user's order.
    void channelOrder()
    {
        const auto first = [this] {
            return m_tv->channels()->index(0).data(ChannelModel::NameRole).toString();
        };
        QVERIFY(m_tv->askForOrder());
        m_tv->channels()->setEditing(true);
        m_tv->channels()->moveRow(0, 2);
        m_tv->channels()->setEditing(false);
        QCOMPARE(first(), u"Channel 101"_s);
        QVERIFY(m_tv->askForOrder());

        m_tv->setChannelOrder(TvController::MyOrder);
        QVERIFY(!m_tv->askForOrder());
        QSignalSpy loading(m_tv.get(), &TvController::loadingChannelsChanged);
        m_tv->importServerList();
        QTRY_COMPARE(loading.size(), 2);
        QCOMPARE(first(), u"Channel 101"_s);

        m_tv->setChannelOrder(TvController::ServerOrder);
        m_tv->importServerList();
        QTRY_COMPARE(loading.size(), 4);
        QCOMPARE(first(), u"Channel 100"_s);

        m_tv->channels()->sortByName();
        QCOMPARE(m_tv->channelOrder(), int(TvController::MyOrder));
        QCOMPARE(QSettings().value(u"channels/order"_s).toInt(), int(TvController::MyOrder));
    }

    void encryptedAfterChange()
    {
        QVERIFY(start(0));
        m_tv->videoStarted();
        QVERIFY(start(2));
        QTRY_VERIFY_WITH_TIMEOUT(m_tv->message().contains(u"encrypted"), 10000);
        // And it is forgotten on the next channel.
        QVERIFY(start(1));
        QTRY_VERIFY(m_tv->message().startsWith(u"No signal"));
    }
};

QTEST_GUILESS_MAIN(TestTvController)
#include "tst_tvcontroller.moc"
