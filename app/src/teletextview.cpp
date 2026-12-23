// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "teletextview.h"
#include "teletextmodel.h"

#include <QFontDatabase>
#include <QPainter>

using namespace satip;

namespace {

const QColor Colours[8] = {Qt::black, QColor(255, 0, 0), QColor(0, 255, 0), QColor(255, 255, 0),
                           QColor(0, 0, 255), QColor(255, 0, 255), QColor(0, 255, 255), Qt::white};

}

TeletextView::TeletextView(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    m_flashTimer.setInterval(500);
    connect(&m_flashTimer, &QTimer::timeout, this, [this] {
        m_flashOn = !m_flashOn;
        update();
    });
    m_flashTimer.start();
}

void TeletextView::setModel(TeletextModel *model)
{
    if (model == m_model)
        return;
    if (m_model)
        m_model->disconnect(this);
    m_model = model;
    if (m_model) {
        connect(m_model, &TeletextModel::changed, this, [this] {
            emit contentChanged();
            update();
        });
    }
    emit modelChanged();
    emit contentChanged();
    update();
}

void TeletextView::setPage(int page)
{
    if (page == m_page)
        return;
    m_page = page;
    m_subpage = -1;
    m_reveal = false;
    emit pageChanged();
    emit contentChanged();
    update();
}

void TeletextView::setSubpage(int subpage)
{
    if (subpage == m_subpage)
        return;
    m_subpage = subpage;
    emit pageChanged();
    update();
}

void TeletextView::setNumberText(const QString &text)
{
    if (text == m_numberText)
        return;
    m_numberText = text;
    emit pageChanged();
    update();
}

void TeletextView::setReveal(bool reveal)
{
    if (reveal == m_reveal)
        return;
    m_reveal = reveal;
    emit pageChanged();
    update();
}

void TeletextView::setMix(bool mix)
{
    if (mix == m_mix)
        return;
    m_mix = mix;
    emit pageChanged();
    update();
}

bool TeletextView::pageReceived() const
{
    return m_model && m_model->decoder().page(m_page).has_value();
}

void TeletextView::paint(QPainter *painter)
{
    const qreal cw = width() / 40.0;
    const qreal ch = height() / 25.0;
    if (cw <= 0 || ch <= 0)
        return;

    std::optional<TeletextPage> page;
    if (m_model)
        page = m_subpage >= 0 ? m_model->decoder().page(m_page, m_subpage) : m_model->decoder().page(m_page);
    TeletextPage shown = page.value_or(TeletextPage{});
    // Without the page yet, show the header of whatever comes in: it carries the clock.
    if (!page && m_model) {
        const QString header = m_model->decoder().lastHeaderText();
        for (int i = 0; i < header.size() && i < 32; ++i)
            shown.rows[0][8 + i] = quint8(header.at(i).unicode() < 0x80 ? header.at(i).unicode() : ' ');
    }
    const auto cells = renderTeletext(shown);

    // As tall as the cell, then widened: teletext letters fill their cell,
    // a monospace font is narrower.
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPixelSize(100);
    const qreal size = 100 * ch / qMax(1.0, QFontMetricsF(font).height());
    font.setPixelSize(qMax(4, int(size)));
    painter->setFont(font);
    const qreal widen = qBound(1.0, cw * 0.95 / qMax(1.0, QFontMetricsF(font).horizontalAdvance(u'M')), 1.8);
    painter->setRenderHint(QPainter::Antialiasing, false);

    // The page number in the header: what is typed, else the page shown.
    const QString number = m_numberText.isEmpty() ? QString::number(m_page, 16) : m_numberText;
    const QString prefix = QStringLiteral("P%1").arg(number, -3).left(8);

    // Backgrounds first: double height text reaches into the row below.
    for (int row = 0; row < 25; ++row) {
        for (int col = 0; col < 40; ++col) {
            const TeletextCell &c = cells[row][col];
            if (!(m_mix && c.background == 0))
                painter->fillRect(QRectF(col * cw, row * ch, cw + 0.5, ch + 0.5), Colours[c.background & 7]);
        }
    }
    for (int row = 0; row < 25; ++row) {
        for (int col = 0; col < 40; ++col) {
            const TeletextCell &c = cells[row][col];
            const QRectF r(col * cw, row * ch, cw + 0.5, (c.doubleHeight ? 2 * ch : ch) + 0.5);
            QChar glyph = c.ch;
            if (row == 0 && col < 8)
                glyph = col < prefix.size() ? prefix.at(col) : QChar(u' ');
            if ((c.flash && !m_flashOn) || (c.concealed && !m_reveal))
                continue;
            const QColor fg = row == 0 && col < 8 ? (page ? Qt::white : QColor(255, 255, 0)) : Colours[c.foreground & 7];
            if (c.mosaic) {
                // 2 by 3 blocks; separated ones leave a gap.
                const qreal bw = cw / 2, bh = r.height() / 3;
                const qreal gap = c.separated ? qMax(1.0, cw / 8) : 0;
                for (int k = 0; k < 6; ++k) {
                    if (!(c.mosaicBits & (1 << k)))
                        continue;
                    const QRectF b(r.x() + (k % 2) * bw + gap, r.y() + (k / 2) * bh + gap, bw - gap + 0.5, bh - gap + 0.5);
                    painter->fillRect(b, fg);
                }
                continue;
            }
            if (glyph == u' ')
                continue;
            painter->setPen(fg);
            painter->save();
            painter->translate(r.x(), r.y());
            painter->scale(widen, c.doubleHeight ? 2 : 1);
            painter->drawText(QRectF(0, 0, cw / widen, ch), Qt::AlignCenter, QString(glyph));
            painter->restore();
        }
    }
}
