// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QColor>
#include <QObject>
#include <QtQml/qqmlregistration.h>

// Light or dark palette, following the system or chosen, with an accent
// colour. Set on the application, so all controls use it.
class Theme : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int mode READ mode WRITE setMode NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY changed)
    Q_PROPERTY(bool dark READ dark NOTIFY changed)
    Q_PROPERTY(QList<QColor> accents READ accents CONSTANT)
    // Surfaces of the main window, from back to front.
    Q_PROPERTY(QColor ground READ ground NOTIFY changed)
    Q_PROPERTY(QColor surface READ surface NOTIFY changed)
    Q_PROPERTY(QColor raised READ raised NOTIFY changed)
    Q_PROPERTY(QColor selected READ selected NOTIFY changed)
    Q_PROPERTY(QColor line READ line NOTIFY changed)
    Q_PROPERTY(QColor muted READ muted NOTIFY changed)
    // The accent, readable as text and lines on the ground.
    Q_PROPERTY(QColor accentText READ accentText NOTIFY changed)

public:
    enum Mode { System, Light, Dark };
    Q_ENUM(Mode)

    explicit Theme(QObject *parent = nullptr);

    int mode() const { return m_mode; }
    void setMode(int mode);
    QColor accent() const { return m_accent; }
    void setAccent(const QColor &accent);
    bool dark() const { return m_dark; }
    QList<QColor> accents() const;
    QColor ground() const { return m_dark ? QColor(0x0d, 0x0e, 0x11) : QColor(0xea, 0xeb, 0xee); }
    QColor surface() const { return m_dark ? QColor(0x13, 0x15, 0x1a) : QColor(0xf6, 0xf6, 0xf8); }
    QColor raised() const { return m_dark ? QColor(0x1c, 0x1f, 0x26) : QColor(0xff, 0xff, 0xff); }
    QColor selected() const { return m_dark ? QColor(0x23, 0x27, 0x30) : QColor(0xdf, 0xe3, 0xeb); }
    QColor line() const { return m_dark ? QColor(0x23, 0x26, 0x2e) : QColor(0xd9, 0xda, 0xdf); }
    QColor muted() const { return m_dark ? QColor(0x8d, 0x93, 0xa0) : QColor(0x63, 0x67, 0x70); }
    QColor accentText() const { return m_dark ? m_accent.lighter(135) : m_accent.darker(110); }

    static QColor defaultAccent();

signals:
    void changed();

private:
    void apply();

    int m_mode = System;
    QColor m_accent;
    bool m_dark = false;
};
