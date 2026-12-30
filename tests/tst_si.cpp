// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/si.h>

#include <QFile>
#include <QTest>

using namespace satip;
using namespace satip::si;

namespace {

// A long-form section with a valid CRC.
QByteArray longSection(quint8 tableId, quint16 extension, quint8 version, quint8 number, quint8 last,
                       const QByteArray &payload)
{
    QByteArray s;
    const int length = 5 + int(payload.size()) + 4;
    s.append(char(tableId));
    s.append(char(0xB0 | (length >> 8)));
    s.append(char(length & 0xff));
    s.append(char(extension >> 8));
    s.append(char(extension & 0xff));
    s.append(char(0xC1 | (version << 1)));
    s.append(char(number));
    s.append(char(last));
    s.append(payload);
    const quint32 crc = crc32(s.constData(), s.size());
    for (int shift = 24; shift >= 0; shift -= 8)
        s.append(char((crc >> shift) & 0xff));
    return s;
}

// Puts sections into TS packets, each section starting in a new packet.
QByteArray packetize(quint16 pid, const QList<QByteArray> &sections, int &cc)
{
    QByteArray out;
    for (const QByteArray &section : sections) {
        QByteArray rest = section;
        bool first = true;
        while (!rest.isEmpty() || first) {
            QByteArray packet(188, '\xff');
            packet[0] = char(0x47);
            packet[1] = char((first ? 0x40 : 0) | (pid >> 8));
            packet[2] = char(pid & 0xff);
            packet[3] = char(0x10 | (cc++ & 0x0f));
            int pos = 4;
            if (first)
                packet[pos++] = 0; // pointer_field
            const int n = qMin(int(rest.size()), 188 - pos);
            packet.replace(pos, n, rest.left(n));
            rest.remove(0, n);
            out += packet;
            first = false;
        }
    }
    return out;
}

QByteArray bytesOf(std::initializer_list<int> list)
{
    QByteArray b;
    for (int v : list)
        b.append(char(v));
    return b;
}

QByteArray descriptor(quint8 tag, const QByteArray &body)
{
    return QByteArray(1, char(tag)) + char(body.size()) + body;
}

QByteArray loop(const QByteArray &body)
{
    return bytesOf({0xF0 | int(body.size() >> 8), int(body.size() & 0xff)}) + body;
}

QByteArray serviceDescriptor(quint8 type, const QByteArray &provider, const QByteArray &name)
{
    return descriptor(0x48, QByteArray(1, char(type)) + char(provider.size()) + provider + char(name.size()) + name);
}

QByteArray sdtPayload(quint16 onid, QList<QPair<quint16, QByteArray>> services)
{
    QByteArray p = bytesOf({onid >> 8, onid & 0xff, 0xff});
    for (const auto &[id, descriptors] : services)
        p += bytesOf({id >> 8, id & 0xff, 0xFD, 0x80 | int(descriptors.size() >> 8), int(descriptors.size() & 0xff)})
            + descriptors;
    return p;
}

}

class TestSi : public QObject
{
    Q_OBJECT

private slots:
    void crc()
    {
        // The usual check value of CRC-32/MPEG-2.
        QCOMPARE(crc32("123456789", 9), 0x0376E6E7u);
        const QByteArray s = longSection(0, 1, 0, 0, 0, bytesOf({0, 1, 0xE0, 0x20}));
        QCOMPARE(crc32(s.constData(), s.size()), 0u);
    }

    void text_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QString>("text");

        QTest::newRow("empty") << QByteArray() << QString();
        QTest::newRow("ascii") << QByteArray("Das Erste HD") << QStringLiteral("Das Erste HD");
        // ISO 6937: the accent comes before the letter.
        QTest::newRow("6937 umlaut") << QByteArray("M\xC8unchen") << QStringLiteral(u"München");
        QTest::newRow("6937 acute") << QByteArray("Caf\xC2" "e") << QStringLiteral(u"Café");
        QTest::newRow("6937 sharp s") << QByteArray("Stra\xFB" "e") << QStringLiteral(u"Straße");
        QTest::newRow("6937 euro") << QByteArray("5 \xA4") << QStringLiteral(u"5 €");
        QTest::newRow("8859-9 short") << QByteArray("\x05\xDE" "ifa") << QStringLiteral(u"Şifa");
        QTest::newRow("8859-15 long") << QByteArray("\x10\x00\x0F" "5 \xA4", 6) << QStringLiteral(u"5 €");
        QTest::newRow("8859-2 long") << QByteArray("\x10\x00\x02\xA3\xF3" "d\xBF", 7) << QStringLiteral(u"Łódż");
        QTest::newRow("8859-5") << QByteArray("\x01\xBF\xD5\xE0\xD2\xEB\xD9") << QStringLiteral(u"Первый");
        QTest::newRow("ucs2") << QByteArray("\x11\x00" "A\x04\x1F", 5) << QStringLiteral(u"AП");
        QTest::newRow("utf8") << QByteArray("\x15" "Gr\xC3\xBC\xC3\x9F" "e") << QStringLiteral(u"Grüße");
        QTest::newRow("emphasis dropped") << QByteArray("a\x86" "b\x87" "c") << QStringLiteral("abc");
        QTest::newRow("line break") << QByteArray("one\x8Atwo") << QStringLiteral("one\ntwo");
        QTest::newRow("utf8 line break") << QByteArray("\x15one\xEE\x82\x8Atwo") << QStringLiteral("one\ntwo");
    }

    void text()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(QString, text);
        QCOMPARE(decodeText(bytes), text);
    }

    void time()
    {
        // The example of EN 300 468 Annex C: 93/10/13 12:45:00.
        const uchar t[] = {0xC0, 0x79, 0x12, 0x45, 0x00};
        QCOMPARE(decodeMjdTime(t), QDateTime(QDate(1993, 10, 13), QTime(12, 45), QTimeZone::UTC));
        const uchar undefined[] = {0xff, 0xff, 0xff, 0xff, 0xff};
        QVERIFY(!decodeMjdTime(undefined).isValid());
        const uchar duration[] = {0x01, 0x45, 0x30};
        QCOMPARE(decodeBcdDuration(duration), 3600 + 45 * 60 + 30);
    }

    void sectionsAcrossPackets()
    {
        // A section of 400 bytes takes three packets.
        QList<Section> got;
        SectionDemux demux([&](const Section &s) { got << s; });
        demux.addPid(0x100);
        const QByteArray s = longSection(0x42, 7, 3, 0, 0, QByteArray(388, 'x'));
        int cc = 0;
        const QByteArray ts = packetize(0x100, {s}, cc);
        QCOMPARE(ts.size(), 3 * 188);
        // Fed in odd pieces.
        for (int i = 0; i < ts.size(); i += 61)
            demux.feed(ts.constData() + i, qMin<qsizetype>(61, ts.size() - i));
        QCOMPARE(got.size(), 1);
        QCOMPARE(got.first().data, s);
        QCOMPARE(got.first().version(), quint8(3));
        QCOMPARE(got.first().tableIdExtension(), quint16(7));
    }

    void severalSectionsInOnePacket()
    {
        QList<Section> got;
        SectionDemux demux([&](const Section &s) { got << s; });
        demux.addPid(0);
        const QByteArray a = longSection(0, 1, 0, 0, 0, bytesOf({0, 1, 0xE1, 0}));
        const QByteArray b = longSection(0, 2, 0, 0, 0, bytesOf({0, 2, 0xE2, 0}));
        QByteArray packet(188, '\xff');
        packet[0] = 0x47;
        packet[1] = 0x40;
        packet[2] = 0;
        packet[3] = 0x10;
        packet[4] = 0;
        packet.replace(5, a.size(), a);
        packet.replace(5 + a.size(), b.size(), b);
        demux.feed(packet.constData(), packet.size());
        QCOMPARE(got.size(), 2);
        QCOMPARE(got[1].tableIdExtension(), quint16(2));
    }

    void pointerFieldEndsPreviousSection()
    {
        // The second packet holds the tail of the first section and the start of the next.
        QList<Section> got;
        SectionDemux demux([&](const Section &s) { got << s; });
        demux.addPid(0x20);
        const QByteArray a = longSection(0x42, 1, 0, 0, 0, QByteArray(200, 'a'));
        const QByteArray b = longSection(0x42, 2, 0, 0, 0, QByteArray(20, 'b'));
        QByteArray p1(188, '\xff'), p2(188, '\xff');
        p1[0] = p2[0] = 0x47;
        p1[1] = 0x40;
        p2[1] = 0x40;
        p1[2] = p2[2] = 0x20;
        p1[3] = 0x10;
        p2[3] = 0x11;
        p1[4] = 0;
        p1.replace(5, 183, a.left(183));
        const int tail = int(a.size()) - 183;
        p2[4] = char(tail);
        p2.replace(5, tail, a.mid(183));
        p2.replace(5 + tail, b.size(), b);
        demux.feed((p1 + p2).constData(), 376);
        QCOMPARE(got.size(), 2);
        QCOMPARE(got[0].data, a);
        QCOMPARE(got[1].data, b);
    }

    void continityErrorDropsSection()
    {
        QList<Section> got;
        SectionDemux demux([&](const Section &s) { got << s; });
        demux.addPid(0x100);
        int cc = 0;
        QByteArray ts = packetize(0x100, {longSection(0x42, 1, 0, 0, 0, QByteArray(388, 'x'))}, cc);
        ts.remove(188, 188); // lose the middle packet
        ts += packetize(0x100, {longSection(0x42, 2, 0, 0, 0, QByteArray(10, 'y'))}, cc);
        demux.feed(ts.constData(), ts.size());
        QCOMPARE(got.size(), 1);
        QCOMPARE(got.first().tableIdExtension(), quint16(2));
        QCOMPARE(demux.continuityErrors(), 1u);
    }

    void duplicatePacketIgnored()
    {
        QList<Section> got;
        SectionDemux demux([&](const Section &s) { got << s; });
        demux.addPid(0x100);
        int cc = 0;
        QByteArray ts = packetize(0x100, {longSection(0x42, 1, 0, 0, 0, QByteArray(388, 'x'))}, cc);
        ts.insert(188, ts.mid(0, 188));
        demux.feed(ts.constData(), ts.size());
        QCOMPARE(got.size(), 1);
        QCOMPARE(demux.continuityErrors(), 0u);
    }

    void badCrcDropped()
    {
        QList<Section> got;
        SectionDemux demux([&](const Section &s) { got << s; });
        demux.addPid(0x100);
        QByteArray s = longSection(0x42, 1, 0, 0, 0, QByteArray(20, 'x'));
        s[12] = 'z';
        int cc = 0;
        const QByteArray ts = packetize(0x100, {s}, cc);
        demux.feed(ts.constData(), ts.size());
        QCOMPARE(got.size(), 0);
        QCOMPARE(demux.crcErrors(), 1u);
    }

    void satelliteDelivery()
    {
        // Astra 19.2E, 11.494 GHz H, 22000 kS/s, DVB-S2 8PSK 2/3, roll-off 0.35.
        const Descriptor d{0x43, bytesOf({0x01, 0x14, 0x94, 0x00, 0x01, 0x92, 0x86, 0x02, 0x20, 0x00, 0x02})};
        const auto s = parseSatelliteDelivery(d);
        QVERIFY(s);
        QCOMPARE(s->frequencyKhz, 11494000u);
        QCOMPARE(s->orbitalPosition, 192);
        QCOMPARE(s->polarization, Polarization::Horizontal);
        QCOMPARE(s->system, DeliverySystem::DvbS2);
        QCOMPARE(s->modulation, Modulation::Psk8);
        QCOMPARE(s->symbolRate, 22000000u);
        QCOMPARE(s->fec, Fec::F23);
        QCOMPARE(toTuneRequest(*s).toQuery(),
                 QStringLiteral("src=1&freq=11494&pol=h&ro=0.35&msys=dvbs2&mtype=8psk&plts=off&sr=22000&fec=23"));

        // 30.0W, vertical, DVB-S QPSK 3/4, 27500.
        const Descriptor w{0x43, bytesOf({0x01, 0x17, 0x27, 0x50, 0x03, 0x00, 0x21, 0x02, 0x75, 0x00, 0x03})};
        const auto sw = parseSatelliteDelivery(w);
        QVERIFY(sw);
        QCOMPARE(sw->orbitalPosition, -300);
        QCOMPARE(sw->polarization, Polarization::Vertical);
        QCOMPARE(sw->system, DeliverySystem::DvbS);
        QVERIFY(!sw->rollOff);
        QCOMPARE(sw->symbolRate, 27500000u);
    }

    void cableDelivery()
    {
        // 346 MHz, 256-QAM, 6900 kS/s.
        const Descriptor d{0x44, bytesOf({0x03, 0x46, 0x00, 0x00, 0xFF, 0xF0, 0x05, 0x00, 0x69, 0x00, 0x0F})};
        const auto c = parseCableDelivery(d);
        QVERIFY(c);
        QCOMPARE(c->frequencyKhz, 346000u);
        QCOMPARE(c->modulation, Modulation::Qam256);
        QCOMPARE(c->symbolRate, 6900000u);
        QCOMPARE(toTuneRequest(*c).toQuery(), QStringLiteral("freq=346&msys=dvbc&mtype=256qam&sr=6900"));
    }

    void terrestrialDelivery()
    {
        // 506 MHz in 10 Hz units, 8 MHz, 16-QAM 2/3, 1/4, 8k.
        const quint32 f = 50600000;
        const Descriptor d{0x5A, bytesOf({int(f >> 24), int((f >> 16) & 0xff), int((f >> 8) & 0xff), int(f & 0xff),
                                          0x1F, 0x41, 0x1A, 0xff, 0xff, 0xff, 0xff})};
        const auto t = parseTerrestrialDelivery(d);
        QVERIFY(t);
        QCOMPARE(t->frequencyHz, 506000000u);
        QCOMPARE(t->bandwidthMhz, 8.0);
        QCOMPARE(t->modulation, Modulation::Qam16);
        QCOMPARE(t->codeRate, Fec::F23);
        QCOMPARE(t->guardInterval, GuardInterval::G1_4);
        QCOMPARE(t->transmissionMode, TransmissionMode::T8k);
    }

    void t2Delivery()
    {
        // plp 0, T2 system 26117, SISO 8 MHz, 19/256, 32k, one cell at 570 MHz.
        const quint32 f = 57000000;
        const Descriptor d{0x7F, bytesOf({0x04, 0x00, 0x66, 0x05, 0x00, 0xD4, 0x00, 0x01, int(f >> 24),
                                          int((f >> 16) & 0xff), int((f >> 8) & 0xff), int(f & 0xff), 0x00})};
        const auto t = parseT2Delivery(d);
        QVERIFY(t);
        QCOMPARE(t->plpId, 0);
        QCOMPARE(t->t2SystemId, 26117);
        QCOMPARE(t->bandwidthMhz, 8.0);
        QCOMPARE(t->guardInterval, GuardInterval::G19_256);
        QCOMPARE(t->transmissionMode, TransmissionMode::T32k);
        QCOMPARE(t->centreFrequenciesHz, QList<quint32>{570000000u});
        QCOMPARE(toTuneRequest(*t, 570).toQuery(),
                 QStringLiteral("freq=570&bw=8&msys=dvbt2&tmode=32k&gi=19256&plp=0&t2id=26117&sm=0"));
    }

    void pmtStreams()
    {
        QByteArray es;
        auto add = [&](quint8 type, quint16 pid, const QByteArray &desc) {
            es += bytesOf({type, 0xE0 | (pid >> 8), pid & 0xff, 0xF0 | int(desc.size() >> 8), int(desc.size() & 0xff)})
                + desc;
        };
        add(0x24, 0x100, {});
        add(0x06, 0x101, descriptor(0x7A, bytesOf({0x00})) + descriptor(0x0A, QByteArray("deu") + char(0)));
        add(0x03, 0x102, descriptor(0x0A, QByteArray("nar") + char(3)));
        add(0x06, 0x103, descriptor(0x59, QByteArray("deu") + bytesOf({0x10, 0, 1, 0, 1})));
        add(0x06, 0x104, descriptor(0x56, QByteArray("deu") + bytesOf({0x09, 0x00})));
        const QByteArray payload = bytesOf({0xE1, 0x00}) + loop(descriptor(0x09, bytesOf({0x17, 0x22, 0xE0, 0x50})))
            + es;
        Section s{0x1000, longSection(0x02, 28106, 4, 0, 0, payload)};
        const auto pmt = parsePmt(s);
        QVERIFY(pmt);
        QCOMPARE(pmt->programNumber, quint16(28106));
        QCOMPARE(pmt->pcrPid, quint16(0x100));
        QVERIFY(pmt->scrambled);
        QCOMPARE(pmt->streams.size(), 5);
        QCOMPARE(pmt->streams[0].kind, ElementaryStream::Kind::Video);
        QCOMPARE(pmt->streams[0].codec, QStringLiteral("HEVC"));
        QCOMPARE(pmt->streams[1].kind, ElementaryStream::Kind::Audio);
        QCOMPARE(pmt->streams[1].codec, QStringLiteral("E-AC-3"));
        QCOMPARE(pmt->streams[1].language, QStringLiteral("deu"));
        QCOMPARE(pmt->streams[2].audioType, quint8(3));
        QCOMPARE(pmt->streams[3].kind, ElementaryStream::Kind::Subtitles);
        QCOMPARE(pmt->streams[4].kind, ElementaryStream::Kind::Teletext);
    }

    void applications()
    {
        const auto app = [](int control, int id, const QByteArray &descriptors) {
            return bytesOf({0, 0, 0, 0x11, 0, id, control}) + loop(descriptors);
        };
        const auto http = [](const QByteArray &base) {
            return descriptor(0x02, bytesOf({0, 3, 1}) + char(base.size()) + base + char(0));
        };
        const QByteArray start = descriptor(0x00, bytesOf({5, 0, 0, 1, 1, 1, 0xFF, 7, 1}))
            + descriptor(0x01, QByteArray("deu") + char(5) + "Start") + http("http://tv.example.org/")
            + descriptor(0x15, "red/index.html?ch=1");
        // Only in the broadcast (DSM-CC), and with a broken length inside.
        const QByteArray carousel = descriptor(0x02, bytesOf({0, 1, 1, 0, 0}));
        const QByteArray broken = descriptor(0x02, bytesOf({0, 3, 1, 200, 'h'})) + descriptor(0x01, bytesOf({'d', 'e', 'u', 99}));
        const QByteArray payload = loop({}) + loop(app(1, 10, start) + app(2, 11, carousel) + app(2, 12, broken));
        const QByteArray table = longSection(0x74, 0x10, 3, 0, 0, payload);

        const auto ait = parseAit(Section{0x200, table});
        QVERIFY(ait);
        QCOMPARE(ait->applicationType, Ait::HbbTv);
        QVERIFY(!ait->test);
        QCOMPARE(ait->applications.size(), 3);
        QCOMPARE(ait->applications[0].organisationId, 0x11u);
        QCOMPARE(ait->applications[0].applicationId, quint16(10));
        QCOMPARE(ait->applications[0].control, quint8(Application::AutoStart));
        QCOMPARE(ait->applications[0].priority, quint8(7));
        QCOMPARE(ait->applications[0].name, QStringLiteral("Start"));
        QCOMPARE(ait->applications[0].url, QStringLiteral("http://tv.example.org/red/index.html?ch=1"));
        QVERIFY(ait->applications[1].url.isEmpty());
        QVERIFY(ait->applications[2].url.isEmpty() && ait->applications[2].name.isEmpty());

        // Cut off anywhere, it must not read past the end.
        for (int n = 0; n < payload.size(); ++n)
            parseAit(Section{0x200, longSection(0x74, 0x10, 3, 0, 0, payload.left(n))});

        // The decoder finds it through the PMT, also when two programs share it.
        QList<Ait> aits;
        Decoder::Callbacks cb;
        cb.ait = [&](const Ait &a) { aits << a; };
        Decoder::Options options;
        options.ait = true;
        Decoder decoder(cb, options);
        int cc0 = 0, cc1 = 0, cc2 = 0, ccAit = 0;
        const QByteArray stream = bytesOf({0xE1, 0x00, 0xF0, 0x00, 0x05, 0xE2, 0x00}) + loop(descriptor(0x6F, bytesOf({0, 0x10, 0xE3})));
        const auto pat = [](int version, const QByteArray &programs) { return longSection(0, 1, quint8(version), 0, 0, programs); };
        const QByteArray one = bytesOf({0, 1, 0xE1, 0x01});
        const QByteArray two = bytesOf({0, 2, 0xE1, 0x02});
        decoder.feed(packetize(0x200, {table}, ccAit));
        QCOMPARE(aits.size(), 0);
        decoder.feed(packetize(0, {pat(0, one + two)}, cc0));
        decoder.feed(packetize(0x101, {longSection(2, 1, 0, 0, 0, stream)}, cc1));
        decoder.feed(packetize(0x102, {longSection(2, 2, 0, 0, 0, stream)}, cc2));
        QVERIFY(decoder.pids().contains(0x200));
        decoder.feed(packetize(0x200, {table, table}, ccAit));
        QCOMPARE(aits.size(), 1);
        QCOMPARE(aits[0].pid, quint16(0x200));
        decoder.feed(packetize(0, {pat(1, two)}, cc0));
        QVERIFY(decoder.pids().contains(0x200));
        decoder.feed(packetize(0, {pat(2, {})}, cc0));
        QVERIFY(!decoder.pids().contains(0x200));
    }

    void eventDescriptors()
    {
        QByteArray d = descriptor(0x4D, QByteArray("deu") + char(9) + QByteArray("Tagesscha") + char(5) + "\x05\xDE" "ifa");
        // Extended text in two parts, each with its own table byte.
        d += descriptor(0x4E, bytesOf({0x01}) + "deu" + char(0) + char(5) + QByteArray("\x15" "Gr\xC3\xBC"));
        d += descriptor(0x4E, bytesOf({0x11}) + "deu" + char(0) + char(4) + QByteArray("\x15\xC3\x9F" "e"));
        d += descriptor(0x54, bytesOf({0x23, 0x00}));
        d += descriptor(0x55, QByteArray("DEU") + char(0x09));
        QByteArray event = bytesOf({0x12, 0x34, 0xC0, 0x79, 0x12, 0x45, 0x00, 0x00, 0x15, 0x00,
                                    0x80 | int(d.size() >> 8), int(d.size() & 0xff)})
            + d;
        const QByteArray payload = bytesOf({0x02, 0x03, 0x21, 0x14, 0x00, 0x4E}) + event;
        Section s{Pid::Eit, longSection(0x4E, 2001, 1, 0, 1, payload)};
        const auto eit = parseEit(s);
        QVERIFY(eit);
        QVERIFY(eit->presentFollowing());
        QCOMPARE(eit->serviceId, quint16(2001));
        QCOMPARE(eit->transportStreamId, quint16(515));
        QCOMPARE(eit->events.size(), 1);
        const Event &e = eit->events.first();
        QCOMPARE(e.eventId, quint16(0x1234));
        QCOMPARE(e.durationSeconds, 15 * 60);
        QCOMPARE(e.runningStatus, quint8(4));
        QCOMPARE(e.name, QStringLiteral("Tagesscha"));
        QCOMPARE(e.shortText, QStringLiteral(u"Şifa"));
        QCOMPARE(e.extendedText, QStringLiteral(u"Grüße"));
        QCOMPARE(e.contentNibbles, QList<quint8>{0x23});
        QCOMPARE(e.minimumAge, 12);
    }

    void decoderMergesSectionsAndVersions()
    {
        QList<Sdt> sdts;
        QList<Pmt> pmts;
        Decoder::Callbacks cb;
        cb.sdt = [&](const Sdt &s) { sdts << s; };
        cb.pmt = [&](const Pmt &p) { pmts << p; };
        Decoder decoder(cb);

        int cc0 = 0, cc17 = 0, ccPmt = 0;
        const QByteArray pat = longSection(0, 515, 0, 0, 0, bytesOf({0x00, 0x00, 0xE0, 0x10, 0x07, 0xD1, 0xE8, 0x34}));
        const QByteArray pmt = longSection(2, 2001, 0, 0, 0, bytesOf({0xE8, 0x3E, 0xF0, 0x00, 0x24, 0xE8, 0x3E, 0xF0, 0x00}));
        const QByteArray sdt0 = longSection(0x42, 515, 5, 0, 1, sdtPayload(8468, {{2001, serviceDescriptor(0x1f, "ZDFmobil", "ZDF HD")}}));
        const QByteArray sdt1 = longSection(0x42, 515, 5, 1, 1, sdtPayload(8468, {{2002, serviceDescriptor(0x1f, "ZDFmobil", "ZDFinfo HD")}}));

        // The PMT before the PAT is not known yet and ignored.
        decoder.feed(packetize(0x834, {pmt}, ccPmt));
        decoder.feed(packetize(0, {pat}, cc0));
        decoder.feed(packetize(0x834, {pmt}, ccPmt));
        QCOMPARE(pmts.size(), 1);
        QVERIFY(decoder.pids().contains(0x834));

        decoder.feed(packetize(17, {sdt0}, cc17));
        QCOMPARE(sdts.size(), 0);
        decoder.feed(packetize(17, {sdt1, sdt0, sdt1}, cc17));
        QCOMPARE(sdts.size(), 1);
        QCOMPARE(sdts[0].services.size(), 2);
        QCOMPARE(sdts[0].services[1].name, QStringLiteral("ZDFinfo HD"));
        QVERIFY(sdts[0].services[0].isHd());

        // A new version is reported again.
        const QByteArray sdtV6 = longSection(0x42, 515, 6, 0, 0, sdtPayload(8468, {{2001, serviceDescriptor(0x1f, "ZDFmobil", "ZDF")}}));
        decoder.feed(packetize(17, {sdtV6, sdtV6}, cc17));
        QCOMPARE(sdts.size(), 2);
        QCOMPARE(sdts[1].services.first().name, QStringLiteral("ZDF"));
    }

    void recordedMultiplex()
    {
        // The SI of a real DVB-T2 multiplex, with the errors of weak reception.
        QFile file(QStringLiteral(SATIP_TEST_DATA "/si/zdf-mux-si.ts"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::optional<Pat> pat;
        std::optional<Nit> nit;
        std::optional<Sdt> sdt;
        std::optional<TimeInfo> tot;
        QList<Pmt> pmts;
        int events = 0;
        Decoder::Callbacks cb;
        cb.pat = [&](const Pat &p) { pat = p; };
        cb.nit = [&](const Nit &n) { nit = n; };
        cb.sdt = [&](const Sdt &s) { sdt = s; };
        cb.pmt = [&](const Pmt &p) { pmts << p; };
        cb.eit = [&](const Eit &e) { events += int(e.events.size()); };
        cb.time = [&](const TimeInfo &t) {
            if (t.fromTot)
                tot = t;
        };
        Decoder decoder(cb);
        decoder.feed(file.readAll());

        QVERIFY(pat);
        QCOMPARE(pat->transportStreamId, quint16(515));
        QCOMPARE(pat->programs.size(), 5);
        QCOMPARE(pmts.size(), 5);
        QVERIFY(nit);
        QCOMPARE(nit->networkName, QStringLiteral("ZDF"));
        QCOMPARE(nit->transportStreams.size(), 1);
        QVERIFY(std::holds_alternative<T2Delivery>(nit->transportStreams.first().delivery));
        QVERIFY(sdt);
        QStringList names;
        for (const Service &s : sdt->services)
            names << s.name;
        QCOMPARE(names, (QStringList{"ZDF HD", "ZDFinfo HD", "zdf_neo HD", "3sat HD", "KiKA HD"}));
        QVERIFY(tot);
        QCOMPARE(tot->offsets.first().country, QStringLiteral("DEU"));
        QCOMPARE(tot->offsets.first().offsetMinutes, 60);
        QVERIFY(events > 5);
        QVERIFY(decoder.demux().crcErrors() > 0); // weak reception: damaged sections are caught
    }

    void garbageDoesNotCrash()
    {
        Decoder decoder({});
        QByteArray junk(188 * 200, 0);
        quint32 x = 12345;
        for (qsizetype i = 0; i < junk.size(); ++i) {
            x = x * 1103515245 + 12345;
            junk[i] = char(x >> 16);
        }
        // Packets with sync bytes and SI PIDs, random rest.
        for (int i = 0; i < 200; ++i) {
            junk[i * 188] = 0x47;
            junk[i * 188 + 1] = char((junk[i * 188 + 1] & 0x40) | 0x00);
            junk[i * 188 + 2] = char(QList<int>{0, 16, 17, 18, 20}[i % 5]);
        }
        decoder.feed(junk);
        QVERIFY(true);
    }
};

QTEST_GUILESS_MAIN(TestSi)
#include "tst_si.moc"
