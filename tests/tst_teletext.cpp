// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "testutil.h"

#include <satip/teletext.h>

#include <QTest>

using namespace satip;

namespace {

constexpr quint8 Ham[16] = {0x15, 0x02, 0x49, 0x5e, 0x64, 0x73, 0x38, 0x2f,
                            0xd0, 0xc7, 0x8c, 0x9b, 0xa1, 0xb6, 0xfd, 0xea};

quint8 reverse(quint8 b)
{
    quint8 r = 0;
    for (int i = 0; i < 8; ++i)
        r |= ((b >> i) & 1) << (7 - i);
    return r;
}

quint8 parity(quint8 c)
{
    return (qPopulationCount(quint8(c & 0x7f)) & 1) ? c & 0x7f : (c & 0x7f) | 0x80;
}

// One teletext packet (42 bytes, first transmitted bit in bit 0).
QByteArray packet(int magazine, int row, const QByteArray &payload)
{
    QByteArray p(42, '\0');
    const int address = (magazine & 7) | (row << 3);
    p[0] = char(Ham[address & 0xf]);
    p[1] = char(Ham[address >> 4]);
    for (int i = 0; i < 40 && i < payload.size(); ++i)
        p[2 + i] = payload[i];
    return p;
}

QByteArray text(const QByteArray &codes)
{
    QByteArray out(40, char(parity(' ')));
    for (int i = 0; i < 40 && i < codes.size(); ++i)
        out[i] = char(parity(quint8(codes[i])));
    return out;
}

// A page header; national is the index into the national option table.
QByteArray header(int page, int national, bool erase = true)
{
    QByteArray h(40, '\0');
    const int c12to14 = ((national & 4) >> 2) | (national & 2) | ((national & 1) << 2);
    const int h8[8] = {page & 0xf, (page >> 4) & 0xf, 0, erase ? 8 : 0, 0, 0, 0, c12to14 << 1};
    for (int i = 0; i < 8; ++i)
        h[i] = char(Ham[h8[i]]);
    const QByteArray t = text("  Test 100 Di 22 Dez 18:00:00 ");
    for (int i = 8; i < 40; ++i)
        h[i] = t[i - 8];
    return h;
}

// The PES payload with the packets, from the data_identifier on.
QByteArray payload(const QList<QByteArray> &packets)
{
    QByteArray body;
    body += char(0x10); // data_identifier
    for (const QByteArray &p : packets) {
        body += char(0x02);
        body += char(44);
        body += '\xe0';
        body += '\xe4';
        for (char c : p)
            body += char(reverse(quint8(c)));
    }
    return body;
}

// Wraps packets into one PES and the TS packets that carry it.
QByteArray ts(quint16 pid, const QList<QByteArray> &packets)
{
    QByteArray pes;
    pes += QByteArray::fromHex("000001bd");
    const QByteArray body = payload(packets);
    // A header of 36 bytes keeps the PES a multiple of 184, as EN 300 472 asks.
    QByteArray head = QByteArray::fromHex("8080") + char(36) + QByteArray(36, '\xff');
    const int length = int(head.size() + body.size());
    pes += char(length >> 8);
    pes += char(length & 0xff);
    pes += head + body;
    QByteArray out;
    for (qsizetype off = 0; off < pes.size(); off += 184) {
        QByteArray tsp(188, '\xff');
        tsp[0] = 0x47;
        tsp[1] = char((off == 0 ? 0x40 : 0) | (pid >> 8));
        tsp[2] = char(pid & 0xff);
        tsp[3] = char(0x10 | ((off / 184) & 0xf));
        const QByteArray chunk = pes.mid(off, 184);
        tsp.replace(4, chunk.size(), chunk);
        out += tsp;
    }
    return out;
}

}

class TestTeletext : public QObject
{
    Q_OBJECT

private slots:
    // NOS teletext on BVN, recorded from cable.
    void recordedPages()
    {
        TeletextDecoder d;
        d.setPid(2534);
        d.feed(readTestFile(QStringLiteral("teletext/france24-bvn.ts")));
        QVERIFY(d.pages().size() > 50);
        QVERIFY(d.pages().contains(0x200));
        QVERIFY(!d.pages().contains(0x100)); // not sent in these 15 seconds

        const auto page = d.page(0x200);
        QVERIFY(page);
        QVERIFY(page->rowText(0).startsWith(QStringLiteral(" NOS-TT 200 di 22 dec")));
        QCOMPARE(page->rowText(4), QStringLiteral(" De Grote Top 2000 Quiz............. 234"));
        QCOMPARE(page->national, 1);
        QCOMPARE(page->links[0], 0x101);
        QCOMPARE(page->links[1], 0x102);
        QCOMPARE(page->links[2], 0x103);
        QCOMPARE(page->links[3], 0x601);

        // The logo in rows 1 to 3 is drawn with mosaics.
        const auto cells = renderTeletext(*page);
        int mosaics = 0;
        for (const auto &c : cells[1])
            mosaics += c.mosaic;
        QVERIFY(mosaics > 5);
        QVERIFY(!cells[4][1].mosaic);

        QCOMPARE(d.nextPage(0x200, 1), 0x201);
        QCOMPARE(d.nextPage(0x200, -1), 0x190);
        QCOMPARE(d.nextPage(0x888, 1), 0x190); // round
        QCOMPARE(d.nextPage(0x150, 1), 0x190);

        // France 24 sends only its subtitle page.
        TeletextDecoder f;
        f.setPid(1474);
        f.feed(readTestFile(QStringLiteral("teletext/france24-bvn.ts")));
        QCOMPARE(f.pages(), QList<int>{0x888});
    }

    void synthetic()
    {
        QByteArray row1 = text("Gr}~e aus K|ln");      // German subset: ü ß ö
        QByteArray row2 = text("\x01" "Rot\x1d" "Blau");  // red text, then red background
        QByteArray row3 = text("\x0d" "Gross");         // double height
        QByteArray row5 = text("\x12\x7f\x1e\x13x");     // green mosaic, hold, yellow mosaic
        QByteArray h = header(0x00, 1);
        // A single bit error in the page tens is corrected.
        h[1] = char(quint8(h[1]) ^ 0x10);

        TeletextDecoder d;
        d.setPid(0x101);
        d.feed(ts(0x101, {packet(1, 0, h), packet(1, 1, row1), packet(1, 2, row2), packet(1, 3, row3), packet(1, 5, row5),
                          // The next page in the magazine ends this one: rows after it are not ours.
                          packet(1, 0, header(0x01, 0)), packet(1, 6, text("other page"))}));
        QCOMPARE(d.pages(), (QList<int>{0x100, 0x101}));
        const auto page = d.page(0x100);
        QVERIFY(page);
        QCOMPARE(page->national, 1);
        QVERIFY(page->rowText(1).startsWith(QStringLiteral("Grüße aus Köln")));
        QVERIFY(!page->rowReceived[6]);
        QVERIFY(d.page(0x101)->rowReceived[6]);

        const auto cells = renderTeletext(*page);
        // Set-after: the colour code itself is a white space, then red.
        QCOMPARE(cells[2][0].ch, QChar(u' '));
        QCOMPARE(cells[2][1].foreground, quint8(1));
        QCOMPARE(cells[2][1].background, quint8(0));
        // Set-at: new background takes the red right away.
        QCOMPARE(cells[2][4].background, quint8(1));
        QCOMPARE(cells[2][5].ch, QChar(u'B'));
        QCOMPARE(cells[2][5].background, quint8(1));
        // Double height covers the row below.
        QVERIFY(cells[3][1].doubleHeight);
        QCOMPARE(cells[3][1].ch, QChar(u'G'));
        QCOMPARE(cells[4][1].ch, QChar(u' '));
        // Mosaics, and the held one shown in place of the colour change.
        QVERIFY(cells[5][1].mosaic);
        QCOMPARE(cells[5][1].mosaicBits, quint8(0x3f));
        QCOMPARE(cells[5][1].foreground, quint8(2));
        QVERIFY(cells[5][3].mosaic);
        QCOMPARE(cells[5][3].mosaicBits, quint8(0x3f));
        QCOMPARE(cells[5][4].foreground, quint8(3));
        QCOMPARE(cells[5][4].mosaicBits, quint8(0x38)); // "x"
    }

    void payloadFromADemuxer()
    {
        // No PID needed: the demuxer picked the stream.
        TeletextDecoder d;
        const QByteArray data = payload({packet(8, 0, header(0x88, 1)), packet(8, 22, text("Untertitel f}r alle"))});
        d.feedPayload(data.constData(), data.size());
        const auto page = d.page(0x888);
        QVERIFY(page);
        QVERIFY(page->rowText(22).startsWith(QStringLiteral("Untertitel für alle")));
        // Not teletext: ignored.
        const QByteArray other = QByteArray(1, '\x99') + data.mid(1);
        TeletextDecoder e;
        e.feedPayload(other.constData(), other.size());
        QVERIFY(e.pages().isEmpty());
    }

    void damagedInput()
    {
        TeletextDecoder d;
        d.setPid(0x101);
        QByteArray h = header(0x00, 0);
        h[1] = char(quint8(h[1]) ^ 0x30); // two bits: the header is dropped
        d.feed(ts(0x101, {packet(1, 0, h), packet(1, 1, text("lost"))}));
        QVERIFY(d.pages().isEmpty());
        // Junk, short PES and other PIDs do not upset it.
        d.feed(QByteArray(188 * 3, char(0x47)));
        d.feed(ts(0x102, {packet(1, 0, header(0x00, 0))}));
        QVERIFY(d.pages().isEmpty());
        d.feed(ts(0x101, {packet(1, 0, header(0x00, 0))}));
        QCOMPARE(d.pages(), QList<int>{0x100});
    }
};

QTEST_GUILESS_MAIN(TestTeletext)
#include "tst_teletext.moc"
