// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>
#include <QTest>

// Spec examples are written with plain line ends; the wire uses CRLF.
inline QByteArray crlf(const char *text)
{
    QByteArray b(text);
    b.replace("\n", "\r\n");
    return b;
}

inline QByteArray readTestFile(const QString &relative)
{
    QFile f(QStringLiteral(SATIP_TEST_DATA "/") + relative);
    if (!f.open(QIODevice::ReadOnly))
        qFatal("cannot open test file %s", qPrintable(f.fileName()));
    return f.readAll();
}
