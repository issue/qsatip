// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/rtp.h>
#include <satip/tsbuffer.h>

#include <QElapsedTimer>
#include <QTest>
#include <QtEndian>

#include <thread>

using namespace satip;

namespace {

QByteArray rtpPacket(quint16 seq, const QByteArray &payload, int csrc = 0, int extensionWords = -1, int padding = 0)
{
    QByteArray p(12, '\0');
    p[0] = char(0x80 | (padding ? 0x20 : 0) | (extensionWords >= 0 ? 0x10 : 0) | csrc);
    p[1] = '\xa1'; // marker bit, payload type 33 (MP2T)
    qToBigEndian<quint16>(seq, p.data() + 2);
    qToBigEndian<quint32>(0x01020304, p.data() + 4);
    qToBigEndian<quint32>(0xcafebabe, p.data() + 8);
    p += QByteArray(4 * csrc, 'c');
    if (extensionWords >= 0) {
        QByteArray ext(4, '\0');
        qToBigEndian<quint16>(quint16(extensionWords), ext.data() + 2);
        p += ext + QByteArray(4 * extensionWords, 'e');
    }
    p += payload;
    if (padding) {
        p += QByteArray(padding - 1, '\0');
        p += char(padding);
    }
    return p;
}

struct Collector
{
    QList<int> values;
    RtpReorderBuffer buffer{[this](const char *data, qsizetype size) {
        QCOMPARE(size, qsizetype(1));
        values.append(uchar(data[0]));
    }};
    void push(quint16 seq) { const char c = char(seq & 0xff); buffer.push(seq, &c, 1); }
};

QList<int> range(int from, int to)
{
    QList<int> l;
    for (int i = from; i <= to; ++i)
        l.append(i & 0xff);
    return l;
}

}

class TestRtp : public QObject
{
    Q_OBJECT

private slots:
    void header()
    {
        const QByteArray payload(1316, 'x');
        auto h = RtpHeader::parse(rtpPacket(4711, payload).constData(), 12 + 1316);
        QVERIFY(h);
        QCOMPARE(h->sequence, 4711);
        QCOMPARE(h->payloadType, 33);
        QVERIFY(h->marker);
        QCOMPARE(h->timestamp, 0x01020304u);
        QCOMPARE(h->ssrc, 0xcafebabeu);
        QCOMPARE(h->payloadOffset, 12);
        QCOMPARE(h->payloadSize, 1316);
    }

    void headerWithCsrcExtensionPadding()
    {
        const QByteArray payload(188, 'x');
        const QByteArray p = rtpPacket(1, payload, 2, 3, 4);
        auto h = RtpHeader::parse(p.constData(), p.size());
        QVERIFY(h);
        QCOMPARE(h->payloadOffset, 12 + 8 + 4 + 12);
        QCOMPARE(h->payloadSize, 188);
        QCOMPARE(p.mid(h->payloadOffset, h->payloadSize), payload);
    }

    void emptyPacket()
    {
        const QByteArray p = rtpPacket(9, {});
        auto h = RtpHeader::parse(p.constData(), p.size());
        QVERIFY(h);
        QCOMPARE(h->payloadSize, 0);
    }

    void badHeaders()
    {
        QVERIFY(!RtpHeader::parse("", 0));
        QVERIFY(!RtpHeader::parse(QByteArray(11, '\x80').constData(), 11));
        QByteArray v1 = rtpPacket(1, "abc");
        v1[0] = char(0x40);
        QVERIFY(!RtpHeader::parse(v1.constData(), v1.size()));
        // CSRC count larger than the packet.
        QByteArray csrc = rtpPacket(1, {});
        csrc[0] = '\x8f';
        QVERIFY(!RtpHeader::parse(csrc.constData(), csrc.size()));
        // Extension length beyond the end.
        QByteArray ext = rtpPacket(1, {}, 0, 0);
        qToBigEndian<quint16>(100, ext.data() + 14);
        QVERIFY(!RtpHeader::parse(ext.constData(), ext.size()));
        // Padding count larger than the payload.
        QByteArray pad = rtpPacket(1, "ab", 0, -1, 2);
        pad[pad.size() - 1] = '\xc8';
        QVERIFY(!RtpHeader::parse(pad.constData(), pad.size()));
        pad[pad.size() - 1] = 0;
        QVERIFY(!RtpHeader::parse(pad.constData(), pad.size()));
    }

    void inOrder()
    {
        Collector c;
        for (int i = 100; i < 150; ++i)
            c.push(quint16(i));
        QCOMPARE(c.values, range(100, 149));
        QCOMPARE(c.buffer.counters().packets, 50u);
        QCOMPARE(c.buffer.counters().lost, 0u);
        QCOMPARE(c.buffer.counters().reordered, 0u);
    }

    void wrapAround()
    {
        Collector c;
        for (int i = 65530; i < 65546; ++i)
            c.push(quint16(i));
        QCOMPARE(c.values, range(65530, 65545));
        QCOMPARE(c.buffer.counters().lost, 0u);
        QCOMPARE(c.buffer.counters().resyncs, 0u);
    }

    void reorder()
    {
        Collector c;
        for (int s : {1, 2, 4, 3, 5, 8, 6, 7, 9})
            c.push(quint16(s));
        QCOMPARE(c.values, range(1, 9));
        QCOMPARE(c.buffer.counters().reordered, 3u); // 3, 6, 7
        QCOMPARE(c.buffer.counters().lost, 0u);
    }

    void reorderAcrossWrap()
    {
        Collector c;
        for (int s : {65534, 0, 65535, 1})
            c.push(quint16(s));
        QCOMPARE(c.values, QList<int>({0xfe, 0xff, 0, 1}));
        QCOMPARE(c.buffer.counters().reordered, 1u);
    }

    void loss()
    {
        Collector c;
        c.push(1);
        // 2 never comes; it is given up once the window is full.
        for (int i = 3; i <= 3 + RtpReorderBuffer::Window; ++i)
            c.push(quint16(i));
        QCOMPARE(c.buffer.counters().lost, 1u);
        QList<int> expected = {1};
        expected += range(3, 3 + RtpReorderBuffer::Window);
        QCOMPARE(c.values, expected);
        // Too late now.
        c.push(2);
        QCOMPARE(c.buffer.counters().late, 1u);
        QCOMPARE(c.values.size(), expected.size());
    }

    void flushGivesUpHoles()
    {
        Collector c;
        for (int s : {1, 3, 6})
            c.push(quint16(s));
        QCOMPARE(c.values, QList<int>({1}));
        c.buffer.flush();
        QCOMPARE(c.values, QList<int>({1, 3, 6}));
        QCOMPARE(c.buffer.counters().lost, 3u); // 2, 4, 5
        c.push(7);
        QCOMPARE(c.values.last(), 7);
    }

    void duplicates()
    {
        Collector c;
        for (int s : {1, 3, 3, 2, 2})
            c.push(quint16(s));
        QCOMPARE(c.values, range(1, 3));
        QCOMPARE(c.buffer.counters().duplicates, 1u); // the second 3, while held
        QCOMPARE(c.buffer.counters().late, 1u);       // the second 2, already handed on
        QCOMPARE(c.buffer.counters().packets, 3u);
    }

    void bigJumpIsResync()
    {
        Collector c;
        c.push(10);
        c.push(11);
        c.push(30000);
        c.push(30001);
        QCOMPARE(c.values, QList<int>({10, 11, 30000 & 0xff, 30001 & 0xff}));
        QCOMPARE(c.buffer.counters().resyncs, 1u);
        QCOMPARE(c.buffer.counters().lost, 0u);
        // And backwards, as after a server restart.
        c.push(5);
        c.push(6);
        QCOMPARE(c.buffer.counters().resyncs, 2u);
        QCOMPARE(c.values.last(), 6);
    }

    void emptyPacketsCounted()
    {
        int delivered = 0;
        RtpReorderBuffer b([&](const char *, qsizetype) { ++delivered; });
        b.push(1, nullptr, 0);
        b.push(2, nullptr, 0);
        const char x = 'x';
        b.push(3, &x, 1);
        QCOMPARE(delivered, 1);
        QCOMPARE(b.counters().packets, 3u);
        QCOMPARE(b.counters().emptyPackets, 2u);
    }

    void randomShuffleWithinWindow()
    {
        // Every packet arrives, each at most a few places off: nothing lost.
        Collector c;
        QList<int> order;
        for (int i = 0; i < 1000; ++i)
            order.append(i);
        for (int i = 1; i + 4 < order.size(); i += 5)
            std::swap(order[i], order[i + 4]);
        for (int seq : std::as_const(order))
            c.push(quint16(seq));
        QCOMPARE(c.buffer.counters().lost, 0u);
        QCOMPARE(c.values.size(), 1000);
        for (int i = 0; i < 1000; ++i)
            QCOMPARE(c.values[i], i & 0xff);
    }

    void tsBufferBasics()
    {
        TsBuffer b(188 * 10);
        int notified = 0;
        b.setDataCallback([&] { ++notified; });
        b.write(QByteArray(188 * 3, 'a').constData(), 188 * 3);
        b.write(QByteArray(188 * 2, 'b').constData(), 188 * 2);
        QCOMPARE(notified, 1); // not again until something was read
        QCOMPARE(b.bytesAvailable(), 188 * 5);
        char out[188 * 4];
        QCOMPARE(b.read(out, sizeof out), qsizetype(188 * 4));
        QCOMPARE(out[0], 'a');
        QCOMPARE(out[188 * 3], 'b');
        QCOMPARE(b.readAll(), QByteArray(188, 'b'));
        QCOMPARE(b.readAll(), QByteArray());
        b.write("x", 1);
        QCOMPARE(notified, 2);
        // A partial read re-arms it too: the reader is told about new data
        // even when it left some behind.
        b.write("yz", 2);
        QCOMPARE(notified, 2);
        char one;
        QCOMPARE(b.read(&one, 1), qsizetype(1));
        b.write("w", 1);
        QCOMPARE(notified, 3);
    }

    void tsBufferOverflowDropsWholePackets()
    {
        TsBuffer b(188 * 4);
        b.write(makePackets(0, 3).constData(), 188 * 3);
        b.write(makePackets(3, 3).constData(), 188 * 3);
        QCOMPARE(b.bytesDropped(), 188u * 2);
        QCOMPARE(b.bytesWritten(), 188u * 6);
        const QByteArray all = b.readAll();
        QCOMPARE(all.size(), 188 * 4);
        QCOMPARE(int(all[1]), 2); // packets 2..5 survive
        QCOMPARE(int(all[188 * 3 + 1]), 5);

        // One write larger than the whole buffer keeps its newest part.
        b.write(makePackets(10, 6).constData(), 188 * 6);
        const QByteArray big = b.readAll();
        QCOMPARE(big.size(), 188 * 4);
        QCOMPARE(int(big[1]), 12);
    }

    void tsBufferWrapAround()
    {
        TsBuffer b(188 * 4);
        QByteArray read;
        for (int i = 0; i < 20; ++i) {
            b.write(makePackets(i * 3, 3).constData(), 188 * 3);
            read += b.readAll();
        }
        QCOMPARE(read.size(), 188 * 60);
        for (int i = 0; i < 60; ++i)
            QCOMPARE(int(uchar(read[i * 188 + 1])), i);
    }

    void tsBufferWait()
    {
        TsBuffer b(188 * 10);
        QVERIFY(!b.waitForData(10));
        std::thread writer([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            b.write(QByteArray(188, 'a').constData(), 188);
        });
        QVERIFY(b.waitForData(5000));
        writer.join();
        b.readAll();
        std::thread waker([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            b.wakeReaders();
        });
        QElapsedTimer t;
        t.start();
        QVERIFY(!b.waitForData(5000));
        QVERIFY(t.elapsed() < 4000);
        waker.join();
    }

    void tsBufferThreads()
    {
        TsBuffer b(188 * 1000);
        constexpr int total = 50000;
        std::thread writer([&] {
            for (int i = 0; i < total; i += 7)
                b.write(makePackets(i, std::min(7, total - i)).constData(), 188 * std::min(7, total - i));
        });
        QByteArray all;
        char chunk[188 * 64];
        while (all.size() + qsizetype(b.bytesDropped()) < qsizetype(total) * 188) {
            const qsizetype n = b.read(chunk, sizeof chunk);
            all.append(chunk, n);
        }
        writer.join();
        all += b.readAll();
        QCOMPARE(all.size() % 188, 0);
        QCOMPARE(quint64(all.size()) + b.bytesDropped(), quint64(total) * 188);
        // What arrived is in order, with nothing torn.
        int last = -1;
        for (qsizetype i = 0; i < all.size(); i += 188) {
            QCOMPARE(all[i], char(0x47));
            const int v = qFromBigEndian<qint32>(all.constData() + i + 4);
            QVERIFY(v > last);
            last = v;
        }
    }

    void tsBufferTap()
    {
        TsBuffer buffer;
        auto packet = [](quint16 pid) {
            QByteArray p(188, '\xff');
            p[0] = 0x47;
            p[1] = char(pid >> 8);
            p[2] = char(pid & 0xff);
            return p;
        };
        const QByteArray one = packet(18);
        buffer.write(one.constData(), one.size());
        QVERIFY(buffer.takeTapped().isEmpty()); // no tap yet
        buffer.setTapPids({0, 18});
        const QByteArray four = packet(18) + packet(100) + packet(0) + packet(18);
        buffer.write(four.constData(), four.size());
        const QByteArray tapped = buffer.takeTapped();
        QCOMPARE(tapped.size(), 3 * 188);
        QCOMPARE(uchar(tapped[2]), uchar(18));
        QCOMPARE(uchar(tapped[188 + 2]), uchar(0));
        QVERIFY(buffer.takeTapped().isEmpty());
        // The main reader still gets everything.
        QCOMPARE(buffer.bytesAvailable(), 5 * 188);
    }

    void tsBufferPidStatistics()
    {
        TsBuffer buffer;
        auto packet = [](quint16 pid, int cc, bool scrambled = false, bool error = false) {
            QByteArray p(188, '\xff');
            p[0] = 0x47;
            p[1] = char((error ? 0x80 : 0) | pid >> 8);
            p[2] = char(pid & 0xff);
            p[3] = char((scrambled ? 0x80 : 0) | 0x10 | cc);
            return p;
        };
        QByteArray data;
        for (int cc : {0, 1, 2, 2, 5, 6}) // a duplicate, then 3 and 4 missing
            data += packet(100, cc);
        data += packet(200, 15, true) + packet(200, 0, true) + packet(300, 7, false, true);
        buffer.write(data.constData(), data.size());
        const auto stats = buffer.pidStatistics();
        QCOMPARE(stats.size(), 3);
        QCOMPARE(stats[0].pid, quint16(100));
        QCOMPARE(stats[0].packets, quint64(6));
        QCOMPARE(stats[0].continuityErrors, quint64(2));
        QVERIFY(!stats[0].scrambled);
        QCOMPARE(stats[1].continuityErrors, quint64(0)); // 15 wraps to 0
        QVERIFY(stats[1].scrambled);
        QCOMPARE(buffer.transportErrors(), quint64(1));
        buffer.resetStatistics();
        QVERIFY(buffer.pidStatistics().isEmpty());
    }

private:
    static QByteArray makePackets(int first, int count)
    {
        QByteArray out(count * 188, '\0');
        for (int i = 0; i < count; ++i) {
            out[i * 188] = 0x47;
            out[i * 188 + 1] = char(first + i);
            qToBigEndian<qint32>(first + i, out.data() + i * 188 + 4);
        }
        return out;
    }

};

QTEST_GUILESS_MAIN(TestRtp)
#include "tst_rtp.moc"
