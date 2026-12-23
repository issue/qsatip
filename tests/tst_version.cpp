// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/version.h>

#include <QTest>

class TestVersion : public QObject
{
    Q_OBJECT

private slots:
    void notEmpty()
    {
        QVERIFY(!satip::version().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestVersion)
#include "tst_version.moc"
