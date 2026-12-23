// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QPointer>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class TeletextModel;

// Paints one teletext page.
class TeletextView : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(TeletextModel *model READ model WRITE setModel NOTIFY modelChanged)
    Q_PROPERTY(int page READ page WRITE setPage NOTIFY pageChanged)
    // -1: the newest subpage.
    Q_PROPERTY(int subpage READ subpage WRITE setSubpage NOTIFY pageChanged)
    // Shown in place of the page number in the header, e.g. digits being typed.
    Q_PROPERTY(QString numberText READ numberText WRITE setNumberText NOTIFY pageChanged)
    Q_PROPERTY(bool reveal READ reveal WRITE setReveal NOTIFY pageChanged)
    // Black background cells drawn see-through, over the picture.
    Q_PROPERTY(bool mix READ mix WRITE setMix NOTIFY pageChanged)
    Q_PROPERTY(bool pageReceived READ pageReceived NOTIFY contentChanged)

public:
    explicit TeletextView(QQuickItem *parent = nullptr);

    TeletextModel *model() const { return m_model; }
    void setModel(TeletextModel *model);
    int page() const { return m_page; }
    void setPage(int page);
    int subpage() const { return m_subpage; }
    void setSubpage(int subpage);
    QString numberText() const { return m_numberText; }
    void setNumberText(const QString &text);
    bool reveal() const { return m_reveal; }
    void setReveal(bool reveal);
    bool mix() const { return m_mix; }
    void setMix(bool mix);
    bool pageReceived() const;

    void paint(QPainter *painter) override;

signals:
    void modelChanged();
    void pageChanged();
    void contentChanged();

private:
    QPointer<TeletextModel> m_model;
    int m_page = 0x100;
    int m_subpage = -1;
    QString m_numberText;
    bool m_reveal = false;
    bool m_mix = false;
    bool m_flashOn = true;
    QTimer m_flashTimer;
};
