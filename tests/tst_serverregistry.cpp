// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "serverregistry.h"

#include <QTest>
#include <QTimeZone>

using namespace satip;
using namespace Qt::StringLiterals;
using Event = ServerRegistry::Event;
using Type = ServerRegistry::Event::Type;

namespace {

const QDateTime t0 = QDateTime(QDate(2026, 1, 1), QTime(12, 0), QTimeZone::UTC);
const QString uuid = QStringLiteral("50c958a8-e839-4b96-b7ae-8f9d989e136c");

SsdpMessage alive(const QString &location, quint32 bootId = 1, int maxAge = 1800)
{
    SsdpMessage m;
    m.kind = SsdpMessage::Kind::Notify;
    m.notifyType = SsdpMessage::NotifyType::Alive;
    m.target = QString::fromLatin1(kSatIpServerUrn);
    m.uuid = uuid;
    m.location = location;
    m.maxAge = maxAge;
    m.bootId = bootId;
    m.configId = 0;
    return m;
}

ServerDescription description(const QString &name)
{
    ServerDescription d;
    d.friendlyName = name;
    d.uuid = uuid;
    d.capabilities = {{DeliverySystem::DvbS2, 4}};
    return d;
}

QList<Type> types(const QList<Event> &events)
{
    QList<Type> t;
    for (const Event &e : events)
        t.append(e.type);
    return t;
}

const QHostAddress lan(QStringLiteral("192.168.1.10"));

}

class TestServerRegistry : public QObject
{
    Q_OBJECT

private slots:
    void addedAfterDescription()
    {
        ServerRegistry r;
        auto ev = r.handleMessage(alive(u"http://192.168.1.20/desc.xml"_s), lan, 24, t0);
        QCOMPARE(types(ev), QList<Type>{Type::Fetch});
        QCOMPARE(ev[0].url, QUrl(u"http://192.168.1.20/desc.xml"_s));
        QVERIFY(!r.find(uuid));
        QVERIFY(r.servers().isEmpty());

        // Duplicate replies while the fetch runs do not start another.
        QVERIFY(r.handleMessage(alive(u"http://192.168.1.20/desc.xml"_s), lan, 24, t0).isEmpty());

        ev = r.descriptionFetched(uuid, ev[0].url, description(u"Box"_s), t0);
        QCOMPARE(types(ev), QList<Type>{Type::Added});
        QVERIFY(r.find(uuid));
        QCOMPARE(r.find(uuid)->displayName(), u"Box");
        QCOMPARE(r.find(uuid)->bootId, 1u);
        QCOMPARE(r.find(uuid)->expires, t0.addSecs(1800));

        // Refresh without changes is quiet.
        QVERIFY(r.handleMessage(alive(u"http://192.168.1.20/desc.xml"_s), lan, 24, t0.addSecs(10)).isEmpty());
    }

    void failedFetchRetriedOnNextMessage()
    {
        ServerRegistry r;
        const QUrl url(u"http://192.168.1.20/desc.xml"_s);
        r.handleMessage(alive(url.toString()), lan, 24, t0);
        QVERIFY(r.descriptionFailed(uuid, url).isEmpty());
        QCOMPARE(types(r.handleMessage(alive(url.toString()), lan, 24, t0)), QList<Type>{Type::Fetch});
    }

    void expiry()
    {
        ServerRegistry r;
        const QUrl url(u"http://192.168.1.20/desc.xml"_s);
        r.handleMessage(alive(url.toString(), 1, 100), lan, 24, t0);
        r.descriptionFetched(uuid, url, description(u"Box"_s), t0);

        QVERIFY(r.expire(t0.addSecs(99)).isEmpty());
        // A renewal moves the expiry.
        r.handleMessage(alive(url.toString(), 1, 100), lan, 24, t0.addSecs(50));
        QVERIFY(r.expire(t0.addSecs(120)).isEmpty());
        QCOMPARE(types(r.expire(t0.addSecs(150))), QList<Type>{Type::Removed});
        QVERIFY(!r.find(uuid));
    }

    void byebye()
    {
        ServerRegistry r;
        const QUrl url(u"http://192.168.1.20/desc.xml"_s);
        r.handleMessage(alive(url.toString()), lan, 24, t0);
        r.descriptionFetched(uuid, url, description(u"Box"_s), t0);

        SsdpMessage bye;
        bye.kind = SsdpMessage::Kind::Notify;
        bye.notifyType = SsdpMessage::NotifyType::ByeBye;
        bye.target = QString::fromLatin1(kSatIpServerUrn);
        bye.uuid = uuid;
        QCOMPARE(types(r.handleMessage(bye, lan, 24, t0)), QList<Type>{Type::Removed});
        QVERIFY(!r.find(uuid));
        // A byebye for an unknown server is ignored.
        QVERIFY(r.handleMessage(bye, lan, 24, t0).isEmpty());
    }

    void bootIdChange()
    {
        ServerRegistry r;
        const QUrl url(u"http://192.168.1.20/desc.xml"_s);
        r.handleMessage(alive(url.toString(), 5), lan, 24, t0);
        r.descriptionFetched(uuid, url, description(u"Box"_s), t0);

        const auto ev = r.handleMessage(alive(url.toString(), 6), lan, 24, t0.addSecs(5));
        QCOMPARE(types(ev), QList<Type>{Type::Fetch});
        QCOMPARE(types(r.descriptionFetched(uuid, url, description(u"Box 2"_s), t0)), QList<Type>{Type::Changed});
        QCOMPARE(r.find(uuid)->displayName(), u"Box 2");
        QCOMPARE(r.find(uuid)->bootId, 6u);
    }

    void updateDoesNotRefetch()
    {
        ServerRegistry r;
        const QUrl url(u"http://192.168.1.20/desc.xml"_s);
        r.handleMessage(alive(url.toString(), 5), lan, 24, t0);
        r.descriptionFetched(uuid, url, description(u"Box"_s), t0);

        SsdpMessage update = alive(url.toString(), 5);
        update.notifyType = SsdpMessage::NotifyType::Update;
        update.nextBootId = 6;
        QVERIFY(r.handleMessage(update, lan, 24, t0).isEmpty());
        // The new BOOTID is expected now, so an alive with it is no restart.
        QVERIFY(r.handleMessage(alive(url.toString(), 6), lan, 24, t0).isEmpty());
    }

    void bootIdChangeDuringFetch()
    {
        ServerRegistry r;
        const QUrl url(u"http://192.168.1.20/desc.xml"_s);
        r.handleMessage(alive(url.toString(), 1), lan, 24, t0);
        r.descriptionFetched(uuid, url, description(u"Box"_s), t0);
        QCOMPARE(types(r.handleMessage(alive(url.toString(), 2), lan, 24, t0)), QList<Type>{Type::Fetch});
        // Another restart while that fetch runs: fetch once more afterwards.
        QVERIFY(r.handleMessage(alive(url.toString(), 3), lan, 24, t0).isEmpty());
        QCOMPARE(types(r.descriptionFetched(uuid, url, description(u"Box"_s), t0)),
                 QList<Type>({Type::Changed, Type::Fetch}));
    }

    void prefersSameSubnet()
    {
        ServerRegistry r;
        const QUrl other(u"http://10.0.0.20/desc.xml"_s);
        const QUrl local(u"http://192.168.1.20/desc.xml"_s);
        r.handleMessage(alive(other.toString()), QHostAddress(u"10.0.0.5"_s), 8, t0);
        r.descriptionFetched(uuid, other, description(u"Box"_s), t0);
        QCOMPARE(r.find(uuid)->location, other);

        // The same server answers on a second interface; that location came in
        // through 192.168.1.10/24, still sameSubnet for both. The newer wins.
        auto ev = r.handleMessage(alive(local.toString()), lan, 24, t0.addSecs(1));
        QCOMPARE(types(ev), QList<Type>{Type::Fetch});
        QCOMPARE(r.find(uuid)->location, local);
        QCOMPARE(r.find(uuid)->locations.size(), 2);

        // A location that is not in the subnet it arrived on loses.
        ServerRegistry r2;
        r2.handleMessage(alive(u"http://172.16.0.1/desc.xml"_s), lan, 24, t0.addSecs(5));
        r2.handleMessage(alive(local.toString()), lan, 24, t0);
        QCOMPARE(r2.find(uuid), nullptr);
        r2.descriptionFetched(uuid, local, description(u"Box"_s), t0);
        QCOMPARE(r2.find(uuid)->location, local);
    }

    void addressChangeKeepsIdentity()
    {
        ServerRegistry r;
        const QUrl a(u"http://192.168.1.20/desc.xml"_s);
        const QUrl b(u"http://192.168.1.21/desc.xml"_s);
        r.handleMessage(alive(a.toString(), 1, 100), lan, 24, t0);
        r.descriptionFetched(uuid, a, description(u"Box"_s), t0);
        r.handleMessage(alive(b.toString(), 1, 100), lan, 24, t0.addSecs(60));
        r.descriptionFetched(uuid, b, description(u"Box"_s), t0.addSecs(60));
        // The old address expires, the server stays.
        const auto ev = r.expire(t0.addSecs(120));
        QVERIFY(!types(ev).contains(Type::Removed));
        QCOMPARE(r.find(uuid)->locations, QList<QUrl>{b});
    }

    void manual()
    {
        ServerRegistry r;
        QList<Event> ev;
        const QUrl url(u"http://192.168.1.20:8875/desc.xml"_s);
        const QString id = r.addManual(url, description(u"Box"_s), t0, &ev);
        QCOMPARE(id, uuid);
        QCOMPARE(types(ev), QList<Type>{Type::Added});
        QVERIFY(r.find(uuid)->manual);
        QVERIFY(!r.find(uuid)->expires.isValid());
        QVERIFY(r.expire(t0.addYears(1)).isEmpty());

        // Also found by SSDP: no second Added, and SSDP expiry does not remove it.
        r.handleMessage(alive(url.toString(), 1, 10), lan, 24, t0);
        QVERIFY(!types(r.expire(t0.addSecs(20))).contains(Type::Removed));
        QVERIFY(r.find(uuid));
        QVERIFY(r.find(uuid)->manual);

        QCOMPARE(types(r.removeManual(uuid)), QList<Type>{Type::Removed});
        QVERIFY(!r.find(uuid));
    }

    void manualWithoutUdn()
    {
        ServerRegistry r;
        ServerDescription d = description(u"Box"_s);
        d.uuid.clear();
        const QString id = r.addManual(QUrl(u"http://10.1.1.1:8875/desc.xml"_s), d, t0, nullptr);
        QCOMPARE(id, u"manual:10.1.1.1:8875");
    }

    void ignored()
    {
        ServerRegistry r;
        SsdpMessage m = alive(u"http://192.168.1.20/desc.xml"_s);
        m.target = u"upnp:rootdevice"_s;
        QVERIFY(r.handleMessage(m, lan, 24, t0).isEmpty());
        m = alive(u"not a url"_s);
        QVERIFY(r.handleMessage(m, lan, 24, t0).isEmpty());
        m = alive(u"http://192.168.1.20/desc.xml"_s);
        m.kind = SsdpMessage::Kind::SearchRequest;
        QVERIFY(r.handleMessage(m, lan, 24, t0).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestServerRegistry)
#include "tst_serverregistry.moc"
