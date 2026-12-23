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

    static QColor defaultAccent();

signals:
    void changed();

private:
    void apply();

    int m_mode = System;
    QColor m_accent;
    bool m_dark = false;
};
