// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/satip_export.h>

#include <QByteArray>
#include <QChar>
#include <QList>
#include <QMap>

#include <array>
#include <optional>

namespace satip {

// A teletext page as broadcast (ETS 300 706 level 1). Rows hold the raw
// 7-bit codes, so attributes and mosaics stay as sent; row 0 has the header
// in columns 8 to 39.
struct SATIP_EXPORT TeletextPage
{
    int number = 0;  // magazine and page as hex: 0x100 to 0x8ff
    int subpage = 0; // the subcode, 0 when the page has none
    int national = 0; // national option C12-C14 (0 English, 1 German, ...)
    bool subtitle = false;
    bool newsflash = false;
    std::array<std::array<quint8, 40>, 25> rows{};
    std::array<bool, 25> rowReceived{};
    // FLOF links for the red, green, yellow and blue keys, and the index (0 when not sent).
    std::array<int, 6> links{};

    QString rowText(int row) const; // characters only, for tests and search
};

// One displayed cell after the spacing attributes are applied.
struct SATIP_EXPORT TeletextCell
{
    QChar ch = u' ';
    quint8 foreground = 7; // 0 black, 1 red, 2 green, 3 yellow, 4 blue, 5 magenta, 6 cyan, 7 white
    quint8 background = 0;
    bool mosaic = false;   // draw ch's 2x3 blocks (mosaicBits) instead of a glyph
    quint8 mosaicBits = 0; // bit 0 top left ... bit 5 bottom right
    bool separated = false;
    bool flash = false;
    bool concealed = false;
    bool doubleHeight = false; // this cell covers the row below too
};

// Applies the attributes of a level 1 page.
SATIP_EXPORT std::array<std::array<TeletextCell, 40>, 25> renderTeletext(const TeletextPage &page);

// Collects teletext pages from the TS packets of one PID (EN 300 472).
class SATIP_EXPORT TeletextDecoder
{
public:
    void setPid(quint16 pid);
    quint16 pid() const { return m_pid; }
    void clear();
    // Whole TS packets; packets of other PIDs are skipped.
    void feed(const QByteArray &ts);
    // One PES payload from the data_identifier on, as a demuxer gives it.
    void feedPayload(const char *data, qsizetype size);

    // The newest subpage of a page.
    std::optional<TeletextPage> page(int number) const;
    std::optional<TeletextPage> page(int number, int subpage) const;
    QList<int> subpages(int number) const;
    QList<int> pages() const;
    // The next or previous page that was received, for page up and down.
    int nextPage(int number, int direction) const;
    // Incremented each time a page changes.
    quint64 revision() const { return m_revision; }
    // The header row of the page being received last, for the clock.
    QString lastHeaderText() const { return m_lastHeader; }

private:
    void handlePes(const QByteArray &pes);
    void handlePayload(const quint8 *d, qsizetype size);
    void handlePacket(const quint8 *data); // 42 bytes, bit order fixed

    struct Magazine
    {
        int page = -1;
        int subpage = 0;
    };

    quint16 m_pid = 0;
    QByteArray m_pes;
    bool m_inPes = false;
    std::array<Magazine, 8> m_magazines{};
    QMap<int, QMap<int, TeletextPage>> m_pages;
    QMap<int, int> m_newestSubpage;
    quint64 m_revision = 0;
    QString m_lastHeader;
};

}
