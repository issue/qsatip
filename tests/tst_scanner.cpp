// SPDX-License-Identifier: GPL-3.0-or-later
#include "fakeserver.h"

#include <satip/m3u.h>
#include <satip/scanner.h>
#include <satip/scantables.h>
#include <satip/si.h>

#include <QSignalSpy>
#include <QTest>
#include <QUrlQuery>

using namespace satip;

namespace {

QByteArray bytesOf(std::initializer_list<int> list)
{
    QByteArray b;
    for (int v : list)
        b.append(char(v));
    return b;
}

QByteArray section(quint8 tableId, quint16 extension, const QByteArray &payload)
{
    QByteArray s;
    const int length = 5 + int(payload.size()) + 4;
    s += bytesOf({tableId, 0xB0 | (length >> 8), length & 0xff, extension >> 8, extension & 0xff, 0xC1, 0, 0});
    s += payload;
    const quint32 crc = si::crc32(s.constData(), s.size());
    s += bytesOf({int(crc >> 24), int((crc >> 16) & 0xff), int((crc >> 8) & 0xff), int(crc & 0xff)});
    return s;
}

QByteArray descriptor(quint8 tag, const QByteArray &body)
{
    return QByteArray(1, char(tag)) + char(body.size()) + body;
}

QByteArray loop(const QByteArray &body)
{
    return bytesOf({0xF0 | int(body.size() >> 8), int(body.size() & 0xff)}) + body;
}

// TS packets for a section; the continuity counter is set when sending.
QList<QByteArray> packets(quint16 pid, const QByteArray &sec)
{
    QList<QByteArray> list;
    QByteArray rest = sec;
    bool first = true;
    while (!rest.isEmpty()) {
        QByteArray p(188, char(0xff));
        p[0] = 0x47;
        p[1] = char((first ? 0x40 : 0) | (pid >> 8));
        p[2] = char(pid & 0xff);
        p[3] = 0x10;
        int pos = 4;
        if (first)
            p[pos++] = 0;
        const int n = qMin(int(rest.size()), 188 - pos);
        p.replace(pos, n, rest.left(n));
        rest.remove(0, n);
        list << p;
        first = false;
    }
    return list;
}

struct FakeService
{
    quint16 sid;
    QByteArray name;
    quint8 type; // 0x01 TV, 0x02 radio, 0x19 HD
    int lcn;     // 0: none
    bool scrambled = false;
};

struct FakeMux
{
    double freq;
    QString msys; // the system it locks with
    quint16 tsid;
    quint16 onid = 0x2114;
    QList<FakeService> services;
    QList<double> nitCable; // other transport streams in the NIT, as cable frequencies
    int quality = 15;
    bool sendPat = true;
    bool reportLock = true;

    quint16 pmtPid(quint16 sid) const { return quint16(0x100 + (sid & 0xff)); }
    quint16 videoPid(quint16 sid) const { return quint16(0x1000 + (sid & 0xff) * 4); }
    quint16 audioPid(quint16 sid) const { return quint16(0x1001 + (sid & 0xff) * 4); }

    QList<QByteArray> tsPackets() const
    {
        QList<QByteArray> out;
        QByteArray pat = bytesOf({0, 0, 0xE0, 0x10});
        for (const FakeService &s : services)
            pat += bytesOf({s.sid >> 8, s.sid & 0xff, 0xE0 | (pmtPid(s.sid) >> 8), pmtPid(s.sid) & 0xff});
        if (sendPat)
            out += packets(si::Pid::Pat, section(0x00, tsid, pat));

        QByteArray sdt = bytesOf({onid >> 8, onid & 0xff, 0xff});
        for (const FakeService &s : services) {
            const QByteArray d = descriptor(0x48, QByteArray(1, char(s.type)) + char(4) + "Prov" + char(s.name.size()) + s.name);
            sdt += bytesOf({s.sid >> 8, s.sid & 0xff, 0xFC, (s.scrambled ? 0x90 : 0x80) | int(d.size() >> 8), int(d.size() & 0xff)})
                + d;
        }
        out += packets(si::Pid::Sdt, section(0x42, tsid, sdt));

        for (const FakeService &s : services) {
            const quint16 v = videoPid(s.sid), a = audioPid(s.sid);
            QByteArray pmt = bytesOf({0xE0 | (v >> 8), v & 0xff}) + loop({});
            if (s.type != 0x02)
                pmt += bytesOf({0x1B, 0xE0 | (v >> 8), v & 0xff, 0xF0, 0x00});
            const QByteArray lang = descriptor(0x0A, QByteArray("deu") + char(0));
            pmt += bytesOf({0x03, 0xE0 | (a >> 8), a & 0xff, 0xF0, int(lang.size())}) + lang;
            out += packets(pmtPid(s.sid), section(0x02, s.sid, pmt));
        }

        // NIT: this stream with its LCNs, then the cable ones.
        QByteArray tsLoop;
        QByteArray lcns;
        for (const FakeService &s : services) {
            if (s.lcn)
                lcns += bytesOf({s.sid >> 8, s.sid & 0xff, 0xFC | (s.lcn >> 8), s.lcn & 0xff});
        }
        const QByteArray own = lcns.isEmpty() ? QByteArray() : descriptor(0x83, lcns);
        tsLoop += bytesOf({tsid >> 8, tsid & 0xff, onid >> 8, onid & 0xff}) + loop(own);
        quint16 otherTsid = 0x500;
        for (double f : nitCable) {
            // BCD frequency in 100 Hz units, 256-QAM, 6900 kS/s.
            const QString digits = QStringLiteral("%1").arg(qRound(f * 10000), 8, 10, QLatin1Char('0'));
            QByteArray bcd;
            for (int i = 0; i < 8; i += 2)
                bcd += char(digits.at(i).digitValue() << 4 | digits.at(i + 1).digitValue());
            const QByteArray d = descriptor(0x44, bcd + bytesOf({0xFF, 0xF0, 0x05, 0x00, 0x69, 0x00, 0x0F}));
            tsLoop += bytesOf({otherTsid >> 8, otherTsid & 0xff, onid >> 8, onid & 0xff}) + loop(d);
            ++otherTsid;
        }
        const QByteArray name = descriptor(0x40, "TestNet");
        out += packets(si::Pid::Nit, section(0x40, 0x3001, loop(name) + loop(tsLoop)));
        return out;
    }
};

// Serves the muxes through a FakeRtspServer.
class FakeAir
{
public:
    explicit FakeAir(FakeRtspServer &server)
    {
        server.tsSource = [this](const QByteArray &query, int count) { return ts(query, count); };
        server.rtcpText = [this](const QByteArray &query) { return rtcp(query); };
    }

    QList<FakeMux> muxes;
    QList<QByteArray> tunedQueries;

private:
    const FakeMux *muxFor(const QByteArray &query) const
    {
        const QUrlQuery q{QString::fromLatin1(query)};
        const double freq = q.queryItemValue(QStringLiteral("freq")).toDouble();
        const QString msys = q.queryItemValue(QStringLiteral("msys"));
        for (const FakeMux &m : muxes) {
            if (qAbs(m.freq - freq) < 0.5 && m.msys == msys)
                return &m;
        }
        return nullptr;
    }

    QByteArray ts(const QByteArray &query, int count)
    {
        if (query != m_lastQuery) {
            m_lastQuery = query;
            m_index = 0;
            m_cached = muxFor(query) ? muxFor(query)->tsPackets() : QList<QByteArray>{};
        }
        QByteArray out;
        for (int i = 0; i < count; ++i) {
            if (m_cached.isEmpty()) {
                QByteArray null(188, char(0xff));
                null[0] = 0x47;
                null[1] = 0x1f;
                null[2] = char(0xff);
                null[3] = 0x10;
                out += null;
                continue;
            }
            QByteArray p = m_cached.at(m_index++ % m_cached.size());
            const quint16 pid = quint16((uchar(p[1]) & 0x1f) << 8 | uchar(p[2]));
            p[3] = char(0x10 | (m_cc[pid]++ & 0x0f));
            out += p;
        }
        return out;
    }

    QByteArray rtcp(const QByteArray &query) const
    {
        const QUrlQuery q{QString::fromLatin1(query)};
        const QString freq = q.queryItemValue(QStringLiteral("freq"));
        const FakeMux *m = muxFor(query);
        const bool lock = m && m->reportLock;
        const int quality = m ? m->quality : 0;
        const QString msys = q.queryItemValue(QStringLiteral("msys"));
        QString tuner;
        if (msys == u"dvbc")
            tuner = QStringLiteral("1,%1,%2,%3,%4,dvbc,256qam,6900,,,,0").arg(lock ? 200 : 0).arg(lock).arg(quality).arg(freq);
        else
            tuner = QStringLiteral("1,%1,%2,%3,%4,8,%5,32k,256qam,1/128,23,0,,0").arg(lock ? 200 : 0).arg(lock).arg(quality).arg(freq, msys);
        return QStringLiteral("ver=1.1;tuner=%1;pids=0").arg(tuner).toLatin1();
    }

    QByteArray m_lastQuery;
    QList<QByteArray> m_cached;
    int m_index = 0;
    QHash<quint16, int> m_cc;
};

Scanner::Options scanOptions(const FakeRtspServer &server)
{
    Scanner::Options o;
    o.host = QStringLiteral("127.0.0.1");
    o.rtspPort = server.port();
    o.lockTimeoutMs = 600;
    o.tablesTimeoutMs = 3000;
    o.requestTimeoutMs = 2000;
    return o;
}

bool runScan(Scanner &scanner, const QList<ScanTarget> &targets, int timeoutMs = 30000)
{
    QSignalSpy finished(&scanner, &Scanner::finished);
    scanner.start(targets);
    return finished.wait(timeoutMs) || finished.size() > 0;
}

}

class TestScanner : public QObject
{
    Q_OBJECT

private slots:
    void bandPlans()
    {
        const BandPlan eu = BandPlan::europe(true);
        QCOMPARE(eu.channels.size(), 8 + 28);
        QCOMPARE(eu.channels.first().frequencyMhz, 177.5);
        QCOMPARE(eu.channels.first().bandwidthMhz, 7.0);
        QCOMPARE(eu.channels.at(8).frequencyMhz, 474.0);
        QCOMPARE(eu.channels.last().frequencyMhz, 690.0);
        QCOMPARE(BandPlan::europe(false).channels.size(), 28);
        QCOMPARE(BandPlan::range(474, 506, 8, 8).channels.size(), 5);

        const auto targets = terrestrialTargets(BandPlan::range(474, 474, 8, 8));
        QCOMPARE(targets.size(), 1);
        QCOMPARE(targets.first().variants.size(), 2);
        QCOMPARE(targets.first().variants[0].toQuery(), QStringLiteral("freq=474&bw=8&msys=dvbt2&plp=0"));
        QCOMPARE(targets.first().variants[1].toQuery(), QStringLiteral("freq=474&bw=8&msys=dvbt"));
    }

    void terrestrialBandScan()
    {
        FakeRtspServer server;
        FakeAir air(server);
        air.muxes << FakeMux{474, "dvbt2", 0x203, 0x2114, {{0x101, "Eins HD", 0x19, 1}, {0x102, "Radio Eins", 0x02, 0}}, {}, 8};
        air.muxes << FakeMux{490, "dvbt", 0x204, 0x2114, {{0x201, "Zwei", 0x01, 2, true}}, {}};
        // The first mux again from another transmitter, with a better signal.
        air.muxes << FakeMux{506, "dvbt2", 0x203, 0x2114, {{0x101, "Eins HD", 0x19, 1}, {0x102, "Radio Eins", 0x02, 0}}, {}, 12};

        Scanner scanner(scanOptions(server));
        QSignalSpy services(&scanner, &Scanner::serviceFound);
        QSignalSpy progress(&scanner, &Scanner::progress);
        QVERIFY(runScan(scanner, terrestrialTargets(BandPlan::range(474, 506, 8, 8))));

        const ChannelList list = scanner.result();
        QCOMPARE(list.transponders.size(), 2);
        QCOMPARE(list.services.size(), 3);
        QCOMPARE(services.size(), 3);
        QCOMPARE(progress.last().at(0).toInt(), 5);
        QCOMPARE(progress.last().at(1).toInt(), 5);

        // By LCN, then the radio without one.
        QCOMPARE(list.services[0].name, QStringLiteral("Eins HD"));
        QCOMPARE(list.services[1].name, QStringLiteral("Zwei"));
        QCOMPARE(list.services[2].name, QStringLiteral("Radio Eins"));

        const ScanService &eins = list.services[0];
        QCOMPARE(eins.lcn, 1);
        QCOMPARE(eins.kind, ScanService::Kind::Tv);
        QVERIFY(eins.hd);
        QCOMPARE(eins.networkName, QStringLiteral("TestNet"));
        QCOMPARE(eins.provider, QStringLiteral("Prov"));
        QCOMPARE(eins.pmtPid, quint16(0x101));
        QCOMPARE(eins.videoPid, quint16(0x1004));
        QCOMPARE(eins.videoCodec, QStringLiteral("H.264"));
        QCOMPARE(eins.audio.size(), 1);
        QCOMPARE(eins.audio.first().language, QStringLiteral("deu"));
        // The better transmitter wins.
        QCOMPARE(eins.tune.freq, 506.0);
        QCOMPARE(eins.tune.toQuery(), QStringLiteral("freq=506&bw=8&msys=dvbt2&plp=0&pids=0,257,4100,4101"));

        QCOMPARE(list.services[1].tune.msys, DeliverySystem::DvbT);
        QVERIFY(list.services[1].scrambled);
        QCOMPARE(list.services[2].kind, ScanService::Kind::Radio);
        QCOMPARE(list.services[2].videoPid, quint16(0));

        // The session was retuned, not set up again, and torn down at the end.
        QCOMPARE(server.count("SETUP"), 1);
        QTRY_COMPARE(server.count("TEARDOWN"), 1);
    }

    void cableNetworkScan()
    {
        FakeRtspServer server;
        FakeAir air(server);
        air.muxes << FakeMux{346, "dvbc", 0x401, 0x0085, {{0x10, "Kabel Eins", 0x01, 0}}, {354, 362}};
        air.muxes << FakeMux{354, "dvbc", 0x500, 0x0085, {{0x20, "Kabel Zwei", 0x01, 0}}, {346, 362}};

        Scanner scanner(scanOptions(server));
        QStringList tuned;
        connect(&scanner, &Scanner::tuning, this, [&](const TuneRequest &r) { tuned << r.toQuery(); });
        QVERIFY(runScan(scanner, cableTargets(BandPlan::range(346, 346, 8, 8), {6900}, {Modulation::Qam256})));

        const ChannelList list = scanner.result();
        QCOMPARE(list.transponders.size(), 2);
        QCOMPARE(list.services.size(), 2);
        // 346 from the list, then 354 and 362 from its NIT; nothing twice.
        QCOMPARE(tuned, (QStringList{"freq=346&msys=dvbc&mtype=256qam&sr=6900", "freq=354&msys=dvbc&mtype=256qam&sr=6900",
                                     "freq=362&msys=dvbc&mtype=256qam&sr=6900"}));
    }

    void patWithoutLockFlag()
    {
        // Some tuners report data but never the lock flag.
        FakeRtspServer server;
        FakeAir air(server);
        FakeMux m{474, "dvbt2", 0x203, 0x2114, {{0x101, "Eins", 0x01, 0}}, {}};
        m.reportLock = false;
        air.muxes << m;
        Scanner scanner(scanOptions(server));
        QVERIFY(runScan(scanner, terrestrialTargets(BandPlan::range(474, 474, 8, 8), true, false)));
        QCOMPARE(scanner.result().services.size(), 1);
    }

    void cancel()
    {
        FakeRtspServer server;
        FakeAir air(server);
        Scanner scanner(scanOptions(server));
        QSignalSpy finished(&scanner, &Scanner::finished);
        QSignalSpy tuning(&scanner, &Scanner::tuning);
        scanner.start(terrestrialTargets(BandPlan::europe(false)));
        QVERIFY(tuning.wait(2000));
        QTRY_VERIFY(server.playing());
        scanner.cancel();
        QCOMPARE(finished.size(), 1);
        QCOMPARE(finished.first().at(0).toBool(), true);
        QVERIFY(!scanner.isRunning());
        QTRY_COMPARE(server.count("TEARDOWN"), 1);
    }

    void serverRefuses()
    {
        FakeRtspServer server;
        server.setupStatus = 404;
        Scanner scanner(scanOptions(server));
        QSignalSpy failed(&scanner, &Scanner::failed);
        QVERIFY(runScan(scanner, terrestrialTargets(BandPlan::range(474, 482, 8, 8))));
        QCOMPARE(failed.size(), 1);
        QVERIFY(!scanner.isRunning());
    }

    void jsonAndM3u()
    {
        ChannelList list;
        list.created = QDateTime(QDate(2026, 12, 22), QTime(15, 0), QTimeZone::UTC);
        list.server = QStringLiteral("192.0.2.82");
        ScanService s;
        s.originalNetworkId = 8468;
        s.transportStreamId = 515;
        s.serviceId = 2001;
        s.name = QStringLiteral(u"Das Erste HD");
        s.provider = QStringLiteral("ARD");
        s.kind = ScanService::Kind::Tv;
        s.hd = true;
        s.lcn = 1;
        s.pmtPid = 0x834;
        s.videoPid = 0x83E;
        s.videoCodec = QStringLiteral("HEVC");
        s.audio = {{0x848, QStringLiteral("E-AC-3"), QStringLiteral("deu"), false}, {0x849, QStringLiteral("MPEG audio"), QStringLiteral("deu"), true}};
        s.tune = *TuneRequest::fromQuery(u"freq=570&bw=8&msys=dvbt2&plp=0");
        s.tune.pids = PidList::of(s.pids());
        ScanService radio;
        radio.name = QStringLiteral(u"Ö1");
        radio.kind = ScanService::Kind::Radio;
        radio.tune = *TuneRequest::fromQuery(u"freq=490&bw=8&msys=dvbt&pids=0,300,301");
        list.services = {radio, s};
        list.sort();
        QCOMPARE(list.services.first().name, QStringLiteral("Das Erste HD"));

        const auto back = ChannelList::fromJson(list.toJson());
        QVERIFY(back);
        QCOMPARE(back->created, list.created);
        QCOMPARE(back->services.size(), 2);
        const ScanService &b = back->services.first();
        QCOMPARE(b.name, s.name);
        QCOMPARE(b.lcn, 1);
        QCOMPARE(b.audio.size(), 2);
        QVERIFY(b.audio[1].audioDescription);
        QCOMPARE(b.tune.toQuery(), s.tune.toQuery());
        QCOMPARE(b.videoCodec, QStringLiteral("HEVC"));
        QCOMPARE(back->services[1].name, QStringLiteral(u"Ö1"));

        QString error;
        QVERIFY(!ChannelList::fromJson("{\"format\": 99}", &error));
        QVERIFY(error.contains(u"format"));

        // The M3U reads back with our own parser.
        const auto entries = parseM3u(list.toM3u(QStringLiteral("192.0.2.82")));
        QCOMPARE(entries.size(), 2);
        QCOMPARE(entries[0].lcn, 1);
        QCOMPARE(entries[0].name, QStringLiteral("Das Erste HD"));
        QCOMPARE(entries[0].type, M3uEntry::Type::Rtsp);
        QCOMPARE(entries[0].tune->toQuery(), s.tune.toQuery());
        QCOMPARE(entries[1].lcn, 2);
        QCOMPARE(entries[1].name, QStringLiteral(u"Ö1"));
    }

    void dvbv5Tables()
    {
        const QByteArray data =
            "# Astra 19.2E\n"
            "[CHANNEL]\n"
            "\tDELIVERY_SYSTEM = DVBS\n"
            "\tFREQUENCY = 12551500\n"
            "\tPOLARIZATION = VERTICAL\n"
            "\tSYMBOL_RATE = 22000000\n"
            "\tINNER_FEC = 5/6\n"
            "\tINVERSION = AUTO\n"
            "\n"
            "[CHANNEL]\n"
            "\tDELIVERY_SYSTEM = DVBS2\n"
            "\tFREQUENCY = 11493750\n"
            "\tPOLARIZATION = HORIZONTAL\n"
            "\tSYMBOL_RATE = 22000000\n"
            "\tINNER_FEC = 2/3\n"
            "\tMODULATION = PSK/8\n"
            "\tROLLOFF = 35\n"
            "\tSTREAM_ID = -1\n"
            "\n"
            "[MIS]\n"
            "\tDELIVERY_SYSTEM = DVBS2\n"
            "\tFREQUENCY = 11000000\n"
            "\tPOLARIZATION = HORIZONTAL\n"
            "\tSYMBOL_RATE = 30000000\n"
            "\tSTREAM_ID = 4\n"
            "\n"
            "[Berlin]\n"
            "\tDELIVERY_SYSTEM = DVBT2\n"
            "\tFREQUENCY = 506000000\n"
            "\tBANDWIDTH_HZ = 8000000\n"
            "\tSTREAM_ID = 0\n"
            "\n"
            "[cable]\n"
            "\tDELIVERY_SYSTEM = DVBC/ANNEX_A\n"
            "\tFREQUENCY = 346000000\n"
            "\tSYMBOL_RATE = 6900000\n"
            "\tMODULATION = QAM/256\n"
            "\n"
            "[atsc]\n"
            "\tDELIVERY_SYSTEM = ATSC\n"
            "\tFREQUENCY = 57028615\n";
        QStringList warnings;
        const auto entries = parseDvbv5(data, 2, &warnings);
        QCOMPARE(entries.size(), 4);
        QCOMPARE(warnings.size(), 2);
        QCOMPARE(entries[0].tune.toQuery(),
                 QStringLiteral("src=2&freq=12551.5&pol=v&ro=0.35&msys=dvbs&mtype=qpsk&plts=off&sr=22000&fec=56"));
        QCOMPARE(entries[1].tune.toQuery(),
                 QStringLiteral("src=2&freq=11493.75&pol=h&ro=0.35&msys=dvbs2&mtype=8psk&plts=off&sr=22000&fec=23"));
        QCOMPARE(entries[2].name, QStringLiteral("Berlin"));
        QCOMPARE(entries[2].tune.toQuery(), QStringLiteral("freq=506&bw=8&msys=dvbt2&plp=0"));
        QCOMPARE(entries[3].tune.toQuery(), QStringLiteral("freq=346&msys=dvbc&mtype=256qam&sr=6900"));
    }
};

QTEST_GUILESS_MAIN(TestScanner)
#include "tst_scanner.moc"
