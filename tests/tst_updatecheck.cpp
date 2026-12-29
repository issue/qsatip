// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "fakeserver.h"
#include "updatecheck.h"

#include <QSettings>
#include <QStandardPaths>
#include <QTest>

using namespace Qt::StringLiterals;

class TestUpdateCheck : public QObject
{
    Q_OBJECT

    std::unique_ptr<FakeHttpServer> m_http;

    QUrl api() const { return QUrl(QString::fromLatin1(m_http->baseUrl() + "/latest")); }
    void release(const QByteArray &tag) { m_http->setFile("/latest", "{\"tag_name\":\"" + tag + "\"}", "application/json"); }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"qsatip-tests"_s);
        QCoreApplication::setApplicationName(u"tst_updatecheck"_s);
        QCoreApplication::setApplicationVersion(u"1.9.0"_s);
    }

    void init()
    {
        QSettings().clear();
        m_http = std::make_unique<FakeHttpServer>();
        release("v1.10.0");
    }

    void asksNobodyUntilAllowed()
    {
        UpdateCheck updates(api(), nullptr);
        updates.checkIfDue();
        updates.setChoice(UpdateCheck::No);
        updates.checkIfDue();
        QTest::qWait(200);
        QCOMPARE(m_http->requests("/latest"), 0);
    }

    void onceADay()
    {
        {
            UpdateCheck updates(api(), nullptr);
            updates.setChoice(UpdateCheck::Yes);
            QTRY_VERIFY(updates.announce());
            QCOMPARE(updates.newVersion(), u"1.10.0"_s);
            QVERIFY(updates.status().isEmpty());
        }
        UpdateCheck updates(api(), nullptr);
        QVERIFY(updates.announce());
        updates.checkIfDue();
        QTest::qWait(200);
        QCOMPARE(m_http->requests("/latest"), 1);
        QSettings().setValue(u"updates/checked"_s, QDateTime::currentDateTimeUtc().addDays(-1));
        updates.checkIfDue();
        QTRY_COMPARE(m_http->requests("/latest"), 2);
    }

    void dismissed()
    {
        UpdateCheck updates(api(), nullptr);
        updates.setChoice(UpdateCheck::Yes);
        QTRY_VERIFY(updates.announce());
        updates.dismiss();
        QVERIFY(!updates.announce());
        release("v1.11.0");
        updates.check();
        QTRY_VERIFY(updates.announce());
    }

    void byHand()
    {
        UpdateCheck updates(api(), nullptr);
        release("v1.9.0");
        updates.check();
        QTRY_COMPARE(updates.status(), u"You have the newest version."_s);
        release("v1.10.0");
        updates.check();
        QTRY_COMPARE(updates.status(), u"QSatIP 1.10.0 is out."_s);
        QVERIFY(!updates.announce());
        m_http->setFile("/latest", "{}", "application/json", 403);
        updates.check();
        QTRY_COMPARE(updates.status(), u"Could not check for a new version."_s);
        QCOMPARE(updates.newVersion(), u"1.10.0"_s);
    }
};

QTEST_GUILESS_MAIN(TestUpdateCheck)
#include "tst_updatecheck.moc"
