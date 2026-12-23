// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/si.h>

#include "sitexttables.h"

#include <QStringDecoder>
#include <QTimeZone>

#include <array>

namespace satip::si {

namespace {

std::array<quint32, 256> makeCrcTable()
{
    std::array<quint32, 256> table{};
    for (quint32 i = 0; i < 256; ++i) {
        quint32 c = i << 24;
        for (int k = 0; k < 8; ++k)
            c = (c & 0x80000000u) ? (c << 1) ^ 0x04C11DB7u : c << 1;
        table[i] = c;
    }
    return table;
}

// Control codes inside DVB text (EN 300 468 Annex A.1). The emphasis codes
// are dropped, the CR/LF code becomes a line break.
void appendChar(QString &out, char32_t c)
{
    if (c == 0x8A || c == 0xE08A) {
        out += u'\n';
        return;
    }
    if ((c >= 0x80 && c <= 0x9F) || (c >= 0xE080 && c <= 0xE09F))
        return;
    if (c < 0x20 && c != u'\n')
        return;
    if (c > 0xFFFF)
        out += QString::fromUcs4(&c, 1);
    else
        out += QChar(char16_t(c));
}

// ISO/IEC 6937 with the euro sign at 0xA4, "character code table 00" of
// EN 300 468. 0xC1-0xCF are accents that go before the letter they belong to.
constexpr char16_t iso6937Upper[96] = {
    0x00A0, 0x00A1, 0x00A2, 0x00A3, 0x20AC, 0x00A5, 0x0000, 0x00A7, 0x00A4, 0x2018, 0x201C, 0x00AB, // A0
    0x2190, 0x2191, 0x2192, 0x2193, 0x00B0, 0x00B1, 0x00B2, 0x00B3, 0x00D7, 0x00B5, 0x00B6, 0x00B7, // AC
    0x00F7, 0x2019, 0x201D, 0x00BB, 0x00BC, 0x00BD, 0x00BE, 0x00BF, 0x0000, 0x0300, 0x0301, 0x0302, // B8
    0x0303, 0x0304, 0x0306, 0x0307, 0x0308, 0x0000, 0x030A, 0x0327, 0x0000, 0x030B, 0x0328, 0x030C, // C4
    0x2015, 0x00B9, 0x00AE, 0x00A9, 0x2122, 0x266A, 0x00AC, 0x00A6, 0x0000, 0x0000, 0x0000, 0x0000, // D0
    0x215B, 0x215C, 0x215D, 0x215E, 0x2126, 0x00C6, 0x0110, 0x00AA, 0x0126, 0x0000, 0x0132, 0x013F, // DC
    0x0141, 0x00D8, 0x0152, 0x00BA, 0x00DE, 0x0166, 0x014A, 0x0149, 0x0138, 0x00E6, 0x0111, 0x00F0, // E8
    0x0127, 0x0131, 0x0133, 0x0140, 0x0142, 0x00F8, 0x0153, 0x00DF, 0x00FE, 0x0167, 0x014B, 0x00AD, // F4
};

QString decode6937(const uchar *p, qsizetype n)
{
    QString out;
    out.reserve(n);
    char16_t pendingAccent = 0;
    for (qsizetype i = 0; i < n; ++i) {
        const uchar b = p[i];
        if (b >= 0xC1 && b <= 0xCF) {
            pendingAccent = iso6937Upper[b - 0xA0];
            continue;
        }
        char16_t c = b < 0xA0 ? char16_t(b) : iso6937Upper[b - 0xA0];
        if (b >= 0xA0 && c == 0)
            continue;
        const qsizetype before = out.size();
        appendChar(out, c);
        if (pendingAccent && out.size() > before) {
            out += QChar(pendingAccent);
            pendingAccent = 0;
        }
    }
    // Base letter plus combining accent into one character.
    return out.normalized(QString::NormalizationForm_C);
}

QString decode8859(int part, const uchar *p, qsizetype n)
{
    QString out;
    out.reserve(n);
    for (qsizetype i = 0; i < n; ++i) {
        const uchar b = p[i];
        if (b < 0xA0 || part == 1) {
            appendChar(out, b);
            continue;
        }
        const char16_t c = part >= 2 && part <= 16 ? detail::iso8859Upper[part][b - 0xA0] : char16_t(b);
        if (c)
            appendChar(out, c);
    }
    return out;
}

QString decodeUcs2(const uchar *p, qsizetype n)
{
    QString out;
    out.reserve(n / 2);
    for (qsizetype i = 0; i + 1 < n; i += 2)
        appendChar(out, char32_t(p[i] << 8 | p[i + 1]));
    return out;
}

QString filtered(const QString &in)
{
    QString out;
    out.reserve(in.size());
    const QList<uint> ucs4 = in.toUcs4();
    for (uint c : ucs4)
        appendChar(out, c);
    return out;
}

QString decodeWith(const char *name, const uchar *p, qsizetype n)
{
    QStringDecoder decoder(name);
    if (!decoder.isValid())
        return decode8859(1, p, n);
    return filtered(decoder.decode(QByteArrayView(reinterpret_cast<const char *>(p), n)));
}

int bcd(uchar b)
{
    const int hi = b >> 4;
    const int lo = b & 0x0f;
    return hi > 9 || lo > 9 ? -1 : hi * 10 + lo;
}

}

quint32 crc32(const char *data, qsizetype size)
{
    static const std::array<quint32, 256> table = makeCrcTable();
    quint32 crc = 0xFFFFFFFFu;
    for (qsizetype i = 0; i < size; ++i)
        crc = (crc << 8) ^ table[((crc >> 24) ^ uchar(data[i])) & 0xff];
    return crc;
}

QString decodeText(const char *data, qsizetype size)
{
    if (size <= 0)
        return {};
    const auto *p = reinterpret_cast<const uchar *>(data);
    const uchar first = p[0];
    if (first >= 0x20)
        return decode6937(p, size);
    if (first >= 0x01 && first <= 0x0B)
        return decode8859(first + 4, p + 1, size - 1);
    switch (first) {
    case 0x10:
        if (size < 3)
            return {};
        return decode8859(p[1] << 8 | p[2], p + 3, size - 3);
    case 0x11:
        return decodeUcs2(p + 1, size - 1);
    case 0x12:
        return decodeWith("EUC-KR", p + 1, size - 1);
    case 0x13:
        return decodeWith("GB2312", p + 1, size - 1);
    case 0x14:
        return decodeWith("Big5", p + 1, size - 1);
    case 0x15:
        return filtered(QString::fromUtf8(data + 1, size - 1));
    case 0x1F:
        // encoding_type_id follows; those encodings are rare, read as Latin-1.
        return size < 2 ? QString() : decode8859(1, p + 2, size - 2);
    default:
        // Reserved table byte: skip it and use the default table.
        return decode6937(p + 1, size - 1);
    }
}

QDateTime decodeMjdTime(const uchar *p)
{
    if (p[0] == 0xff && p[1] == 0xff && p[2] == 0xff && p[3] == 0xff && p[4] == 0xff)
        return {};
    const int mjd = p[0] << 8 | p[1];
    const int h = bcd(p[2]);
    const int m = bcd(p[3]);
    const int s = bcd(p[4]);
    if (h < 0 || m < 0 || s < 0 || h > 23 || m > 59 || s > 60)
        return {};
    const QDate date = QDate::fromJulianDay(qint64(mjd) + 2400001);
    return QDateTime(date, QTime(h, m, qMin(s, 59)), QTimeZone::UTC);
}

int decodeBcdDuration(const uchar *p)
{
    const int h = bcd(p[0]);
    const int m = bcd(p[1]);
    const int s = bcd(p[2]);
    if (h < 0 || m < 0 || s < 0)
        return -1;
    return h * 3600 + m * 60 + s;
}

}
