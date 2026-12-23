// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/teletext.h>

namespace satip {

namespace {

quint8 reverseBits(quint8 b)
{
    b = quint8((b & 0xf0) >> 4 | (b & 0x0f) << 4);
    b = quint8((b & 0xcc) >> 2 | (b & 0x33) << 2);
    b = quint8((b & 0xaa) >> 1 | (b & 0x55) << 1);
    return b;
}

// Hamming 8/4 code words of 0 to 15, first transmitted bit in bit 0.
constexpr quint8 Hamming84[16] = {0x15, 0x02, 0x49, 0x5e, 0x64, 0x73, 0x38, 0x2f,
                                  0xd0, 0xc7, 0x8c, 0x9b, 0xa1, 0xb6, 0xfd, 0xea};

// The value of the code word at most one bit away; -1 for two or more.
int unham84(quint8 b)
{
    for (int v = 0; v < 16; ++v) {
        if (qPopulationCount(quint8(b ^ Hamming84[v])) <= 1)
            return v;
    }
    return -1;
}

// Odd parity; a wrong byte shows as a space.
quint8 oddParity(quint8 b)
{
    return (qPopulationCount(b) & 1) ? quint8(b & 0x7f) : quint8(0x20);
}

// National option subsets (ETS 300 706 table 36): the characters at
// 0x23 0x24 0x40 0x5b 0x5c 0x5d 0x5e 0x5f 0x60 0x7b 0x7c 0x7d 0x7e.
constexpr quint8 NationalPositions[13] = {0x23, 0x24, 0x40, 0x5b, 0x5c, 0x5d, 0x5e, 0x5f, 0x60, 0x7b, 0x7c, 0x7d, 0x7e};
const char16_t *const NationalSets[8] = {
    u"£$@←½→↑#–¼‖¾÷", // English
    u"#$§ÄÖÜ^_°äöüß", // German
    u"#¤ÉÄÖÅÜ_éäöåü", // Swedish, Finnish, Hungarian
    u"£$é°ç→↑#ùàòèì", // Italian
    u"éïàëêùî#èâôûç", // French
    u"ç$¡áéíóú¿üñèà", // Portuguese, Spanish
    u"#ůčťžýířéáěúš", // Czech, Slovak
    u"£$@←½→↑#–¼‖¾÷", // not used: English
};

QChar glyph(quint8 code, int national)
{
    if (code == 0x7f)
        return QChar(0x25a0); // a block
    for (int i = 0; i < 13; ++i) {
        if (NationalPositions[i] == code)
            return QChar(NationalSets[national & 7][i]);
    }
    return QChar(code);
}

}

QString TeletextPage::rowText(int row) const
{
    QString s;
    if (row < 0 || row >= 25)
        return s;
    for (int col = row == 0 ? 8 : 0; col < 40; ++col) {
        const quint8 c = rows[row][col];
        s += c < 0x20 ? QChar(u' ') : glyph(c, national);
    }
    return s;
}

std::array<std::array<TeletextCell, 40>, 25> renderTeletext(const TeletextPage &page)
{
    std::array<std::array<TeletextCell, 40>, 25> out{};
    bool skipNext = false; // the row under a double height row
    for (int row = 0; row < 25; ++row) {
        if (skipNext) {
            skipNext = false;
            // The upper row draws over it; keep its background.
            for (int col = 0; col < 40; ++col) {
                out[row][col] = TeletextCell{};
                out[row][col].background = out[row - 1][col].background;
                out[row][col].ch = u' ';
            }
            continue;
        }
        quint8 fg = 7, bg = 0;
        bool mosaics = false, separated = false, flash = false, conceal = false, doubleHeight = false;
        bool hold = false;
        quint8 heldCode = 0x20;
        bool heldSeparated = false;
        bool rowHasDouble = false;
        for (int col = 0; col < 40; ++col) {
            quint8 code = page.rows[row][col];
            if (row == 0 && col < 8)
                code = 0x20; // filled in by the viewer: the page number
            TeletextCell &cell = out[row][col];
            // "Set-at" attributes act on this cell, "set-after" on the next.
            quint8 nextFg = fg;
            bool nextMosaics = mosaics, nextFlash = flash, nextConceal = conceal, nextDouble = doubleHeight;
            bool nextHold = hold;
            if (code < 0x20) {
                switch (code) {
                case 0x00: case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
                    nextFg = code;
                    nextMosaics = false;
                    nextConceal = false;
                    break;
                case 0x08: nextFlash = true; break;
                case 0x09: flash = nextFlash = false; break;
                case 0x0c:
                    if (doubleHeight)
                        heldCode = 0x20;
                    doubleHeight = nextDouble = false;
                    break;
                case 0x0d: case 0x0f:
                    nextDouble = true;
                    if (row > 0 && row < 23)
                        rowHasDouble = true;
                    break;
                case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
                    nextFg = code - 0x10;
                    nextMosaics = true;
                    nextConceal = false;
                    break;
                case 0x18: conceal = nextConceal = true; break;
                case 0x19: separated = false; break;
                case 0x1a: separated = true; break;
                case 0x1c: bg = 0; break;
                case 0x1d: bg = fg; break;
                case 0x1e: hold = nextHold = true; break;
                case 0x1f: nextHold = false; break;
                default: break;
                }
                cell.background = bg;
                cell.foreground = fg;
                cell.flash = flash;
                cell.concealed = conceal;
                cell.doubleHeight = doubleHeight && row > 0 && row < 23;
                // A spacing attribute shows as a space, or the held mosaic.
                if (mosaics && hold) {
                    cell.mosaic = true;
                    cell.separated = heldSeparated;
                    const quint8 m = heldCode;
                    cell.mosaicBits = quint8((m & 0x1f) | ((m & 0x40) >> 1));
                } else {
                    cell.ch = u' ';
                }
            } else {
                cell.background = bg;
                cell.foreground = fg;
                cell.flash = flash;
                cell.concealed = conceal;
                cell.doubleHeight = doubleHeight && row > 0 && row < 23;
                // Codes 0x40-0x5f "blast through" as letters in mosaic mode.
                if (mosaics && (code & 0x20)) {
                    cell.mosaic = true;
                    cell.separated = separated;
                    cell.mosaicBits = quint8((code & 0x1f) | ((code & 0x40) >> 1));
                    heldCode = code;
                    heldSeparated = separated;
                } else {
                    cell.ch = glyph(code, page.national);
                }
            }
            fg = nextFg;
            if (mosaics != nextMosaics)
                heldCode = 0x20;
            mosaics = nextMosaics;
            flash = nextFlash;
            conceal = nextConceal;
            doubleHeight = nextDouble;
            hold = nextHold;
        }
        skipNext = rowHasDouble;
    }
    return out;
}

void TeletextDecoder::setPid(quint16 pid)
{
    if (pid == m_pid)
        return;
    m_pid = pid;
    clear();
}

void TeletextDecoder::clear()
{
    m_pes.clear();
    m_inPes = false;
    m_magazines = {};
    m_pages.clear();
    m_newestSubpage.clear();
    m_lastHeader.clear();
    ++m_revision;
}

void TeletextDecoder::feed(const QByteArray &ts)
{
    if (!m_pid)
        return;
    for (qsizetype i = 0; i + 188 <= ts.size(); i += 188) {
        const auto *p = reinterpret_cast<const quint8 *>(ts.constData() + i);
        if (p[0] != 0x47 || ((p[1] & 0x1f) << 8 | p[2]) != m_pid)
            continue;
        if (p[1] & 0x80) { // transport error
            m_inPes = false;
            continue;
        }
        const bool start = p[1] & 0x40;
        const int afc = (p[3] >> 4) & 3;
        if (!(afc & 1))
            continue;
        int offset = 4;
        if (afc & 2)
            offset += 1 + p[4];
        if (offset >= 188)
            continue;
        if (start) {
            if (m_inPes && !m_pes.isEmpty())
                handlePes(m_pes);
            m_pes.clear();
            m_inPes = true;
        }
        if (m_inPes)
            m_pes.append(reinterpret_cast<const char *>(p + offset), 188 - offset);
        // A PES with a length is complete once that much is in.
        if (m_inPes && m_pes.size() >= 6) {
            const int length = (quint8(m_pes[4]) << 8) | quint8(m_pes[5]);
            if (length > 0 && m_pes.size() >= 6 + length) {
                handlePes(m_pes.left(6 + length));
                m_pes.clear();
                m_inPes = false;
            }
        }
    }
}

void TeletextDecoder::handlePes(const QByteArray &pes)
{
    if (pes.size() < 9 || quint8(pes[0]) != 0 || quint8(pes[1]) != 0 || quint8(pes[2]) != 1 || quint8(pes[3]) != 0xbd)
        return;
    const int start = 9 + quint8(pes[8]);
    if (start >= pes.size())
        return;
    handlePayload(reinterpret_cast<const quint8 *>(pes.constData()) + start, pes.size() - start);
}

void TeletextDecoder::feedPayload(const char *data, qsizetype size)
{
    if (data && size > 0)
        handlePayload(reinterpret_cast<const quint8 *>(data), size);
}

void TeletextDecoder::handlePayload(const quint8 *d, qsizetype size)
{
    const quint8 dataIdentifier = d[0];
    if (dataIdentifier < 0x10 || dataIdentifier > 0x1f)
        return;
    qsizetype i = 1;
    while (i + 2 <= size) {
        const quint8 id = d[i];
        const int length = d[i + 1];
        if (i + 2 + length > size)
            break;
        // EBU teletext and teletext subtitles: 44 bytes.
        if ((id == 0x02 || id == 0x03) && length == 44) {
            quint8 packet[42];
            for (int k = 0; k < 42; ++k)
                packet[k] = reverseBits(d[i + 4 + k]); // after line offset and framing code
            handlePacket(packet);
        }
        i += 2 + length;
    }
}

void TeletextDecoder::handlePacket(const quint8 *data)
{
    const int a = unham84(data[0]), b = unham84(data[1]);
    if (a < 0 || b < 0)
        return;
    int magazine = a & 7;
    const int packet = (a >> 3) | (b << 1);
    const int magIndex = magazine;
    if (magazine == 0)
        magazine = 8;

    if (packet == 0) {
        int h[8];
        for (int k = 0; k < 8; ++k) {
            h[k] = unham84(data[2 + k]);
            if (h[k] < 0)
                return;
        }
        const int units = h[0], tens = h[1];
        Magazine &m = m_magazines[magIndex];
        // Page FF only ends the page before; its rows belong to no page.
        if (units > 9 || tens > 9) {
            m.page = -1;
            return;
        }
        const int number = magazine << 8 | tens << 4 | units;
        const int subpage = h[2] | (h[3] & 7) << 4 | h[4] << 8 | (h[5] & 3) << 12;
        const bool erase = h[3] & 8;
        const bool newsflash = h[5] & 4;
        const bool subtitle = h[5] & 8;
        const bool serial = h[7] & 1;
        const int n = (h[7] >> 1) & 7;
        const int national = (n & 1) << 2 | (n & 2) | (n & 4) >> 2;
        // In serial mode a header ends the pages of all magazines.
        if (serial) {
            for (Magazine &other : m_magazines)
                other.page = -1;
        }
        m.page = number;
        m.subpage = subpage;
        TeletextPage &page = m_pages[number][subpage];
        if (erase || page.number == 0) {
            page = TeletextPage{};
            page.number = number;
            page.subpage = subpage;
        }
        page.national = national;
        page.newsflash = newsflash;
        page.subtitle = subtitle;
        for (int col = 8; col < 40; ++col)
            page.rows[0][col] = oddParity(data[2 + col]);
        page.rowReceived[0] = true;
        m_newestSubpage[number] = subpage;
        m_lastHeader = page.rowText(0);
        ++m_revision;
        return;
    }

    const Magazine &m = m_magazines[magIndex];
    if (m.page < 0)
        return;
    auto pageIt = m_pages.find(m.page);
    if (pageIt == m_pages.end())
        return;
    auto subIt = pageIt->find(m.subpage);
    if (subIt == pageIt->end())
        return;
    TeletextPage &page = *subIt;
    if (packet >= 1 && packet <= 24) {
        for (int col = 0; col < 40; ++col)
            page.rows[packet][col] = oddParity(data[2 + col]);
        page.rowReceived[packet] = true;
        ++m_revision;
    } else if (packet == 27) {
        const int designation = unham84(data[2]);
        if (designation != 0)
            return;
        for (int link = 0; link < 6; ++link) {
            const quint8 *l = data + 3 + link * 6;
            int h[6];
            bool ok = true;
            for (int k = 0; k < 6; ++k) {
                h[k] = unham84(l[k]);
                ok = ok && h[k] >= 0;
            }
            if (!ok || h[0] > 9 || h[1] > 9) {
                page.links[link] = 0;
                continue;
            }
            const int linkMag = magIndex ^ ((h[3] >> 3) | ((h[5] >> 1) & 6));
            page.links[link] = (linkMag == 0 ? 8 : linkMag) << 8 | h[1] << 4 | h[0];
        }
        ++m_revision;
    }
}

std::optional<TeletextPage> TeletextDecoder::page(int number) const
{
    const auto it = m_newestSubpage.find(number);
    if (it == m_newestSubpage.end())
        return std::nullopt;
    return page(number, *it);
}

std::optional<TeletextPage> TeletextDecoder::page(int number, int subpage) const
{
    const auto it = m_pages.find(number);
    if (it == m_pages.end())
        return std::nullopt;
    const auto sub = it->find(subpage);
    if (sub == it->end())
        return std::nullopt;
    return *sub;
}

QList<int> TeletextDecoder::subpages(int number) const
{
    const auto it = m_pages.find(number);
    return it == m_pages.end() ? QList<int>{} : it->keys();
}

QList<int> TeletextDecoder::pages() const
{
    return m_pages.keys();
}

int TeletextDecoder::nextPage(int number, int direction) const
{
    if (m_pages.isEmpty())
        return number;
    if (direction > 0) {
        const auto it = m_pages.upperBound(number);
        return it == m_pages.end() ? m_pages.firstKey() : it.key();
    }
    auto it = m_pages.lowerBound(number);
    if (it == m_pages.begin())
        return m_pages.lastKey();
    return (--it).key();
}

}
