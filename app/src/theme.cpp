// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "theme.h"

#include <QGuiApplication>
#include <QPalette>
#include <QSettings>
#include <QStyleHints>

using namespace Qt::StringLiterals;

Theme::Theme(QObject *parent) : QObject(parent)
{
    QSettings settings;
    m_mode = qBound(0, settings.value(u"theme/mode"_s, int(System)).toInt(), 2);
    m_accent = QColor(settings.value(u"theme/accent"_s).toString());
    if (!m_accent.isValid())
        m_accent = defaultAccent();
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (m_mode == System)
            apply();
    });
    apply();
}

QColor Theme::defaultAccent()
{
    return QColor(u"#2f7de1"_s);
}

QList<QColor> Theme::accents() const
{
    return {defaultAccent(),     QColor(u"#0e9f8e"_s), QColor(u"#3c9a3c"_s), QColor(u"#d08a0b"_s),
            QColor(u"#d4483b"_s), QColor(u"#c2397a"_s), QColor(u"#7b52c9"_s), QColor(u"#6b7785"_s)};
}

void Theme::setMode(int mode)
{
    mode = qBound(0, mode, 2);
    if (mode == m_mode)
        return;
    m_mode = mode;
    QSettings().setValue(u"theme/mode"_s, mode);
    apply();
}

void Theme::setAccent(const QColor &accent)
{
    if (!accent.isValid() || accent == m_accent)
        return;
    m_accent = accent;
    QSettings().setValue(u"theme/accent"_s, accent.name());
    apply();
}

void Theme::apply()
{
    m_dark = m_mode == Dark
        || (m_mode == System && QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark);
    QPalette p;
    auto set = [&p](QPalette::ColorRole role, const QColor &active, const QColor &disabled) {
        p.setColor(QPalette::All, role, active);
        p.setColor(QPalette::Disabled, role, disabled);
    };
    if (m_dark) {
        set(QPalette::Window, QColor(0x13, 0x15, 0x1a), QColor(0x13, 0x15, 0x1a));
        set(QPalette::WindowText, QColor(0xe9, 0xea, 0xee), QColor(0x7d, 0x83, 0x90));
        set(QPalette::Base, QColor(0x1c, 0x1f, 0x26), QColor(0x18, 0x1b, 0x21));
        set(QPalette::AlternateBase, QColor(0x18, 0x1b, 0x21), QColor(0x18, 0x1b, 0x21));
        set(QPalette::Text, QColor(0xe9, 0xea, 0xee), QColor(0x7d, 0x83, 0x90));
        set(QPalette::Button, QColor(0x23, 0x27, 0x30), QColor(0x1c, 0x1f, 0x26));
        set(QPalette::ButtonText, QColor(0xe9, 0xea, 0xee), QColor(0x7d, 0x83, 0x90));
        set(QPalette::ToolTipBase, QColor(0x23, 0x27, 0x30), QColor(0x23, 0x27, 0x30));
        set(QPalette::ToolTipText, QColor(0xe9, 0xea, 0xee), QColor(0xe9, 0xea, 0xee));
        set(QPalette::PlaceholderText, QColor(0x8d, 0x93, 0xa0), QColor(0x5c, 0x62, 0x70));
        set(QPalette::Light, QColor(0x3a, 0x3f, 0x4b), QColor(0x3a, 0x3f, 0x4b));
        set(QPalette::Midlight, QColor(0x2a, 0x2f, 0x39), QColor(0x2a, 0x2f, 0x39));
        set(QPalette::Mid, QColor(0x1d, 0x20, 0x27), QColor(0x1d, 0x20, 0x27));
        set(QPalette::Dark, QColor(0x0d, 0x0e, 0x11), QColor(0x0d, 0x0e, 0x11));
        set(QPalette::Shadow, QColor(0, 0, 0), QColor(0, 0, 0));
    } else {
        set(QPalette::Window, QColor(0xf3, 0xf3, 0xf5), QColor(0xf3, 0xf3, 0xf5));
        set(QPalette::WindowText, QColor(0x1d, 0x1d, 0x20), QColor(0x9a, 0x9a, 0x9e));
        set(QPalette::Base, QColor(0xff, 0xff, 0xff), QColor(0xf6, 0xf6, 0xf7));
        set(QPalette::AlternateBase, QColor(0xf0, 0xf0, 0xf2), QColor(0xf0, 0xf0, 0xf2));
        set(QPalette::Text, QColor(0x1d, 0x1d, 0x20), QColor(0x9a, 0x9a, 0x9e));
        set(QPalette::Button, QColor(0xfb, 0xfb, 0xfc), QColor(0xf0, 0xf0, 0xf2));
        set(QPalette::ButtonText, QColor(0x1d, 0x1d, 0x20), QColor(0x9a, 0x9a, 0x9e));
        set(QPalette::ToolTipBase, QColor(0xff, 0xff, 0xff), QColor(0xff, 0xff, 0xff));
        set(QPalette::ToolTipText, QColor(0x1d, 0x1d, 0x20), QColor(0x1d, 0x1d, 0x20));
        set(QPalette::PlaceholderText, QColor(0x8a, 0x8a, 0x8e), QColor(0xb0, 0xb0, 0xb4));
        set(QPalette::Light, QColor(0xff, 0xff, 0xff), QColor(0xff, 0xff, 0xff));
        set(QPalette::Midlight, QColor(0xe6, 0xe6, 0xe9), QColor(0xe6, 0xe6, 0xe9));
        set(QPalette::Mid, QColor(0xc4, 0xc4, 0xc8), QColor(0xc4, 0xc4, 0xc8));
        set(QPalette::Dark, QColor(0xa0, 0xa0, 0xa4), QColor(0xa0, 0xa0, 0xa4));
        set(QPalette::Shadow, QColor(0x60, 0x60, 0x64), QColor(0x60, 0x60, 0x64));
    }
    set(QPalette::Highlight, m_accent, m_dark ? QColor(0x44, 0x45, 0x4a) : QColor(0xd0, 0xd0, 0xd4));
    set(QPalette::HighlightedText, QColor(0xff, 0xff, 0xff), m_dark ? QColor(0x80, 0x80, 0x84) : QColor(0x9a, 0x9a, 0x9e));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    set(QPalette::Accent, m_accent, m_accent.darker(140));
#endif
    set(QPalette::Link, m_dark ? m_accent.lighter(140) : m_accent.darker(110), m_accent);
    QGuiApplication::setPalette(p);
    emit changed();
}
