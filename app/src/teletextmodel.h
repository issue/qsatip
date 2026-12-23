// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/teletext.h>

#include <QObject>
#include <QtQml/qqmlregistration.h>

// Teletext of the channel that plays, for TeletextView.
class TeletextModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("from Tv.teletext")
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY changed)

public:
    explicit TeletextModel(QObject *parent = nullptr);

    bool available() const { return m_decoder.pid() != 0; }
    int pageCount() const { return int(m_decoder.pages().size()); }
    const satip::TeletextDecoder &decoder() const { return m_decoder; }

    void setPid(quint16 pid);
    quint16 pid() const { return m_decoder.pid(); }
    void feed(const QByteArray &ts);

    Q_INVOKABLE bool hasPage(int number) const { return m_decoder.page(number).has_value(); }
    Q_INVOKABLE int nextPage(int number, int direction) const { return m_decoder.nextPage(number, direction); }
    Q_INVOKABLE QList<int> subpages(int number) const { return m_decoder.subpages(number); }
    // The red, green, yellow and blue links of a page; 0 where there is none.
    Q_INVOKABLE QList<int> links(int number) const;

signals:
    void availableChanged();
    void changed();

private:
    satip::TeletextDecoder m_decoder;
    quint64 m_revision = 0;
};
