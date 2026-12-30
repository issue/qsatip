// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "channelmodel.h"
#include "channelstore.h"
#include "epgstore.h"
#include "epgupdater.h"
#include "logos.h"
#include "fakeserver.h"

#include <satip/si.h>

#include <QFile>

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace satip;
using namespace Qt::StringLiterals;

namespace {

ScanService service(quint16 sid, const QString &name, ScanService::Kind kind = ScanService::Kind::Tv,
                    std::optional<int> lcn = std::nullopt)
{
    ScanService s;
    s.originalNetworkId = 8468;
    s.transportStreamId = 515;
    s.serviceId = sid;
    s.name = name;
    s.kind = kind;
    s.lcn = lcn;
    s.pmtPid = sid;
    s.tune = *TuneRequest::fromQuery(u"freq=570&bw=8&msys=dvbt2&plp=0");
    s.tune.pids = PidList::of({0, sid});
    return s;
}

ChannelList scan(const QList<ScanService> &services)
{
    ChannelList list;
    list.services = services;
    return list;
}

QStringList names(const ChannelStore &store)
{
    QStringList list;
    for (const Channel &c : store.channels)
        list << c.name;
    return list;
}

QStringList rowNames(const ChannelModel &model)
{
    QStringList list;
    for (int r = 0; r < model.rowCount(); ++r)
        list << model.data(model.index(r), ChannelModel::NameRole).toString();
    return list;
}

}

class TestChannelStore : public QObject
{
    Q_OBJECT

private slots:
    void mergeKeepsUserChanges()
    {
        ChannelStore store;
        store.mergeScan(scan({service(1, "ZDF"), service(2, "3sat"), service(3, "KiKA")}));
        QCOMPARE(names(store), (QStringList{"ZDF", "3sat", "KiKA"}));

        store.move(2, 0);
        store.channels[1].name = QStringLiteral("Zett");
        store.channels[2].hidden = true;
        store.favourites << FavouriteList{QStringLiteral("Kids"), {store.channels[0].key, store.channels[2].key}};

        // A new scan: 3sat is gone, neo is new, ZDF got new PIDs.
        ScanService zdf = service(1, "ZDF");
        zdf.tune.pids = PidList::of({0, 1, 100});
        store.mergeScan(scan({zdf, service(3, "KiKA"), service(4, "zdf_neo")}));
        QCOMPARE(names(store), (QStringList{"KiKA", "Zett", "zdf_neo"}));
        QCOMPARE(store.channels[1].originalName, QStringLiteral("ZDF"));
        QCOMPARE(store.channels[1].service->tune.pids->pids, (QList<quint16>{0, 1, 100}));
        QVERIFY(!store.channels[1].hidden);
        QCOMPARE(store.favourites.first().keys, QStringList{store.channels[0].key});
    }

    void dataServicesLeftOut()
    {
        ChannelStore store;
        store.mergeScan(scan({service(1, "TV"), service(2, "EPG data", ScanService::Kind::Data), service(3, "Radio", ScanService::Kind::Radio)}));
        QCOMPARE(names(store), (QStringList{"TV", "Radio"}));
        QCOMPARE(store.channels[1].kind, Channel::Kind::Radio);
    }

    void entries()
    {
        ChannelStore store;
        store.mergeScan(scan({service(1, "ZDF")}));
        const M3uEntry e = store.entry(0, QStringLiteral("192.0.2.82"));
        QCOMPARE(e.type, M3uEntry::Type::Rtsp);
        QCOMPARE(e.url.toString(), QStringLiteral("rtsp://192.0.2.82/?freq=570&bw=8&msys=dvbt2&plp=0&pids=0,1"));
        QCOMPARE(e.tune->toQuery(), QStringLiteral("freq=570&bw=8&msys=dvbt2&plp=0&pids=0,1"));

        // An M3U entry with the placeholder host of the spec gets the server's.
        ChannelStore m3u;
        m3u.mergeM3u(parseM3u("#EXTM3U\n#EXTINF:0,1. Das Erste HD\nrtsp://@#1/?freq=490&msys=dvbt2&pids=0,100\n",
                              QUrl(QStringLiteral("http://192.0.2.82:8875/desc.xml"))));
        QCOMPARE(m3u.channels.size(), 1);
        const M3uEntry m = m3u.entry(0, QStringLiteral("192.0.2.82"));
        QCOMPARE(m.url.host(), QStringLiteral("192.0.2.82"));
        QCOMPARE(m.name, QStringLiteral("Das Erste HD"));
    }

    void m3uRadio()
    {
        const QByteArray list = "#EXTM3U\n#EXTINF:0,1. Eins\nrtsp://@#1/?freq=386&msys=dvbc&pids=0,100,101\n"
                                "#EXTINF:0 radio=\"true\",2. Welle\nrtsp://@#1/?freq=386&msys=dvbc&pids=0,200,201\n"
                                "#EXTINF:0,3. Klang\nrtsp://@#1/?freq=386&msys=dvbc&pids=0,300,301\n";
        ChannelStore store;
        store.mergeM3u(parseM3u(list));
        QCOMPARE(store.channels[0].kind, Channel::Kind::Tv);
        QCOMPARE(store.channels[1].kind, Channel::Kind::Radio);
        QCOMPARE(store.channels[2].kind, Channel::Kind::Tv);

        // Learned while playing: a reload of a list without the attribute keeps it.
        store.channels[2].kind = Channel::Kind::Radio;
        store.mergeM3u(parseM3u(list));
        QCOMPARE(store.channels[2].kind, Channel::Kind::Radio);
        QCOMPARE(store.channels[0].kind, Channel::Kind::Tv);
    }

    void m3uOrder()
    {
        const auto entry = [](const char *name, int pid) {
            return QByteArray("#EXTINF:0,") + name + "\nrtsp://@#1/?freq=386&msys=dvbc&pids=0," + QByteArray::number(pid) + "\n";
        };
        ChannelStore store;
        store.mergeM3u(parseM3u("#EXTM3U\n" + entry("A", 100) + entry("B", 200) + entry("C", 300)));
        store.move(2, 0);
        store.channels[0].name = QStringLiteral("Mine");
        store.channels[1].hidden = true;
        store.favourites << FavouriteList{QStringLiteral("Fav"), {store.channels[0].key, store.channels[1].key}};
        const QStringList favourites = store.favourites.first().keys;

        const auto list = parseM3u("#EXTM3U\n" + entry("D", 400) + entry("B", 200) + entry("A", 100) + entry("C", 300));
        ChannelStore kept = store;
        kept.mergeM3u(list);
        QCOMPARE(names(kept), (QStringList{"Mine", "A", "B", "D"}));

        store.mergeM3u(list, ChannelStore::Order::List);
        QCOMPARE(names(store), (QStringList{"D", "B", "A", "Mine"}));
        QVERIFY(store.channels[2].hidden);
        QVERIFY(store.channels[3].renamed());
        QCOMPARE(store.favourites.first().keys, favourites);
    }

    void saveAndLoad()
    {
        QTemporaryDir dir;
        ChannelStore store;
        store.mergeScan(scan({service(1, QStringLiteral(u"Ö1"), ScanService::Kind::Radio, 5), service(2, "ZDF")}));
        store.channels[1].name = QStringLiteral("Zett");
        store.channels[0].hidden = true;
        store.favourites << FavouriteList{QStringLiteral("Mine"), {store.channels[1].key}};
        const QString path = dir.filePath(QStringLiteral("sub/list.json"));
        QVERIFY(store.save(path));

        const auto back = ChannelStore::load(path);
        QVERIFY(back);
        QCOMPARE(back->source, ChannelStore::Source::Scan);
        QCOMPARE(names(*back), (QStringList{QStringLiteral(u"Ö1"), "Zett"}));
        QCOMPARE(back->channels[1].originalName, QStringLiteral("ZDF"));
        QVERIFY(back->channels[1].renamed());
        QVERIFY(back->channels[0].hidden);
        QCOMPARE(back->channels[0].lcn, 5);
        QCOMPARE(back->channels[0].kind, Channel::Kind::Radio);
        QCOMPARE(back->favourites.first().name, QStringLiteral("Mine"));
        QCOMPARE(back->entry(1, QStringLiteral("h")).tune->toQuery(), store.entry(1, QStringLiteral("h")).tune->toQuery());

        QString error;
        QVERIFY(!ChannelStore::fromJson("{\"format\": 7}", &error));
        QVERIFY(!error.isEmpty());
    }

    void modelViewsAndNumbers()
    {
        ChannelStore store;
        store.mergeScan(scan({service(1, "ZDF"), service(2, "NDR 2", ScanService::Kind::Radio), service(3, "3sat"),
                              service(4, "KiKA")}));
        ChannelModel model(&store);
        model.reset();
        QCOMPARE(rowNames(model), (QStringList{"ZDF", "NDR 2", "3sat", "KiKA"}));

        model.setHidden(2, true); // 3sat
        QCOMPARE(rowNames(model), (QStringList{"ZDF", "NDR 2", "KiKA"}));
        QCOMPARE(model.number(3), 3); // KiKA moves up a number
        QCOMPARE(model.number(2), 0);

        model.setView(ChannelModel::TvView);
        QCOMPARE(rowNames(model), (QStringList{"ZDF", "KiKA"}));
        model.setView(ChannelModel::RadioView);
        QCOMPARE(rowNames(model), QStringList{"NDR 2"});

        // Editing shows the hidden ones; zapping still skips them.
        model.setView(ChannelModel::AllView);
        model.setEditing(true);
        QCOMPARE(rowNames(model), (QStringList{"ZDF", "NDR 2", "3sat", "KiKA"}));
        QCOMPARE(model.neighbour(1, 1), 3);
        QCOMPARE(model.neighbour(3, 1), 0); // wraps

        model.setFilter(QStringLiteral("k"));
        QCOMPARE(rowNames(model), QStringList{"KiKA"});
        QVERIFY(!model.canReorder());
        model.setFilter({});
        QVERIFY(model.canReorder());
    }

    void modelFilters()
    {
        ChannelStore store;
        auto hd = service(1, "ZDF HD");
        hd.hd = true;
        auto pay = service(2, "RTL HD");
        pay.hd = true;
        pay.scrambled = true;
        store.mergeScan(scan({hd, pay, service(3, "3sat")}));
        ChannelModel model(&store);
        model.reset();
        model.setEditing(true);
        QVERIFY(model.canReorder());
        model.setHdOnly(true);
        QCOMPARE(rowNames(model), (QStringList{"ZDF HD", "RTL HD"}));
        QVERIFY(!model.canReorder());
        model.setAccess(ChannelModel::FreeOnly);
        QCOMPARE(rowNames(model), QStringList{"ZDF HD"});
        model.setHdOnly(false);
        QCOMPARE(rowNames(model), (QStringList{"ZDF HD", "3sat"}));
        model.setAccess(ChannelModel::ScrambledOnly);
        QCOMPARE(rowNames(model), QStringList{"RTL HD"});
        // Zapping follows the filtered view.
        model.setAccess(ChannelModel::FreeOnly);
        QCOMPARE(model.neighbour(0, 1), 2);
    }

    void modelMoveAndFavourites()
    {
        ChannelStore store;
        store.mergeScan(scan({service(1, "A"), service(2, "B"), service(3, "C")}));
        ChannelModel model(&store);
        model.reset();
        QSignalSpy changed(&model, &ChannelModel::changed);

        model.moveRow(2, 0); // not editing: ignored
        QCOMPARE(names(store), (QStringList{"A", "B", "C"}));
        model.setEditing(true);
        model.moveRow(2, 0);
        QCOMPARE(names(store), (QStringList{"C", "A", "B"}));
        QCOMPARE(rowNames(model), (QStringList{"C", "A", "B"}));
        QCOMPARE(model.number(0), 1);
        model.moveRow(0, 2);
        QCOMPARE(names(store), (QStringList{"A", "B", "C"}));

        const int view = model.addFavouriteList(QStringLiteral("Mine"));
        QCOMPARE(view, int(ChannelModel::FirstFavouriteView));
        QCOMPARE(model.viewNames().last(), QStringLiteral("Mine"));
        model.setFavourite(2, 0, true); // C
        model.setFavourite(0, 0, true); // A
        QVERIFY(model.isFavourite(2, 0));
        model.setView(view);
        QCOMPARE(rowNames(model), (QStringList{"C", "A"}));
        // Order inside a list is its own.
        model.moveRow(1, 0);
        QCOMPARE(rowNames(model), (QStringList{"A", "C"}));
        QCOMPARE(names(store), (QStringList{"A", "B", "C"}));
        QCOMPARE(model.neighbour(0, 1), 2);

        model.rename(2, QStringLiteral("See"));
        QCOMPARE(rowNames(model), (QStringList{"A", "See"}));
        model.rename(2, QString());
        QCOMPARE(store.channels[2].name, QStringLiteral("C"));

        model.removeChannel(0);
        QCOMPARE(rowNames(model), QStringList{"C"});
        QCOMPARE(store.favourites.first().keys.size(), 1);

        model.removeFavouriteList(0);
        QCOMPARE(model.view(), int(ChannelModel::AllView));
        QVERIFY(changed.size() >= 8);
    }

    void m3uExport()
    {
        ChannelStore store;
        store.mergeScan(scan({service(1, "ZDF"), service(2, "3sat"), service(3, "KiKA")}));
        store.channels[0].name = QStringLiteral("Zett");
        const QByteArray m3u = store.toM3u({2, 0}, QStringLiteral("192.0.2.82"));
        const auto entries = parseM3u(m3u);
        QCOMPARE(entries.size(), 2);
        QCOMPARE(entries[0].name, QStringLiteral("KiKA"));
        QCOMPARE(entries[0].lcn, 1);
        QCOMPARE(entries[1].name, QStringLiteral("Zett"));
        QCOMPARE(entries[1].url.toString(), QStringLiteral("rtsp://192.0.2.82/?freq=570&bw=8&msys=dvbt2&plp=0&pids=0,1"));

        // The view without hidden channels is what gets exported.
        ChannelModel model(&store);
        model.reset();
        model.setHidden(1, true);
        QCOMPARE(model.exportChannels(), (QList<int>{0, 2}));

        // An exported list imports again.
        ChannelStore again;
        again.mergeM3u(entries);
        QCOMPARE(names(again), (QStringList{"KiKA", "Zett"}));
        QCOMPARE(again.entry(1, QStringLiteral("192.0.2.82")).tune->toQuery(), QStringLiteral("freq=570&bw=8&msys=dvbt2&plp=0&pids=0,1"));
    }

    void epgFromRecording()
    {
        EpgStore epg;
        QVERIFY(epg.open(QStringLiteral(":memory:")));
        QFile file(QStringLiteral(SATIP_TEST_DATA "/si/zdf-mux-si.ts"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        si::Decoder::Callbacks cb;
        int sections = 0;
        cb.eit = [&](const si::Eit &eit) {
            epg.add(eit);
            ++sections;
        };
        si::Decoder::Options o;
        o.eitSchedule = true;
        si::Decoder decoder(cb, o);
        decoder.feed(file.readAll());
        QVERIFY(sections > 5);

        // The recording is from 22 December 2026, 12:43 UTC; ZDF is 8468.515.2001.
        const QString zdf = EpgStore::serviceRef(8468, 515, 2001);
        const QDateTime at(QDate(2026, 12, 22), QTime(12, 43), QTimeZone::UTC);
        const auto nn = epg.nowNextAt(zdf, at);
        QVERIFY(nn.now.isValid());
        QVERIFY(nn.now.start <= at && at < nn.now.end());
        QVERIFY(!nn.now.title.isEmpty());
        QVERIFY(nn.next.isValid());
        QVERIFY(nn.next.start >= nn.now.end()); // the test file has only part of the schedule

        const auto day = epg.events(zdf, at, nn.next.end());
        QVERIFY(day.size() >= 2);
        for (int i = 1; i < day.size(); ++i)
            QVERIFY(day[i - 1].start < day[i].start);
    }

    void epgReplaceAndSearch()
    {
        EpgStore epg;
        QVERIFY(epg.open(QStringLiteral(":memory:")));
        const QDateTime base = QDateTime::currentDateTimeUtc().addSecs(3600);
        auto event = [&](int id, int startMinutes, int minutes, const QString &name, const QString &text = {}) {
            si::Event e;
            e.eventId = quint16(id);
            e.start = base.addSecs(startMinutes * 60);
            e.durationSeconds = minutes * 60;
            e.name = name;
            e.shortText = text;
            e.contentNibbles = {0x23};
            e.minimumAge = 12;
            return e;
        };
        epg.add(QStringLiteral("1.2.3"), {event(1, 0, 60, "Tagesschau"), event(2, 60, 90, u"Tatort"_s, u"Krimi aus Münster"_s)});
        // The schedule changed: a new programme with another id takes the slot.
        epg.add(QStringLiteral("1.2.3"), {event(3, 60, 45, "Sondersendung")});
        const auto list = epg.events(QStringLiteral("1.2.3"), base, base.addSecs(4 * 3600));
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[1].title, QStringLiteral("Sondersendung"));
        QCOMPARE(list[1].genre, 2);
        QCOMPARE(list[1].minimumAge, 12);
        QCOMPARE(EpgStore::genreName(2), QStringLiteral("News / Current affairs"));

        QCOMPARE(epg.search(QStringLiteral("sonder")).size(), 1);
        QCOMPARE(epg.search(QStringLiteral("tagess")).size(), 1);
        QCOMPARE(epg.search(QStringLiteral("100%")).size(), 0);

        epg.prune(base.addSecs(3 * 3600));
        QCOMPARE(epg.events(QStringLiteral("1.2.3"), base, base.addSecs(4 * 3600)).size(), 0);
    }

    // On disk, a thread writes.
    void epgOnDisk()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("epg.sqlite"));
        si::Event e;
        e.eventId = 1;
        e.start = QDateTime::currentDateTimeUtc().addSecs(-60);
        e.durationSeconds = 3600;
        e.name = QStringLiteral("Tagesschau");
        si::Event later = e;
        later.eventId = 2;
        later.start = e.start.addSecs(3600);
        const QString service = QStringLiteral("1.2.3");
        {
            EpgStore epg;
            QVERIFY(epg.open(file));
            QSignalSpy changed(&epg, &EpgStore::changed);
            for (int i = 0; i < 50; ++i)
                epg.add(service, {e});
            QVERIFY(changed.wait(5000));
            QCOMPARE(epg.nowNext(service).now.title, e.name);
            // The same again is not news.
            epg.add(service, {e});
            QVERIFY(!changed.wait(1500));
            QCOMPARE(changed.size(), 1);
            // Another programme took the slot, then the first came back.
            si::Event other = e;
            other.eventId = 3;
            other.name = QStringLiteral("Sondersendung");
            epg.add(service, {other});
            epg.add(service, {e});
            QVERIFY(changed.wait(5000));
            QCOMPARE(epg.nowNext(service).now.title, e.name);
            epg.add(service, {later}); // still waiting when the store goes
        }
        EpgStore again;
        QVERIFY(again.open(file));
        QCOMPARE(again.nowNext(service).now.title, e.name);
        QCOMPARE(again.nowNext(service).next.eventId, 2);
    }

    void guideUpdate()
    {
        // A server that plays the SI of a real multiplex.
        QFile file(QStringLiteral(SATIP_TEST_DATA "/si/zdf-mux-si.ts"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray ts = file.readAll();
        FakeRtspServer server;
        qsizetype pos = 0;
        server.tsSource = [&](const QByteArray &, int count) {
            QByteArray out;
            for (int i = 0; i < count; ++i) {
                out += ts.mid(pos, 188);
                pos = (pos + 188) % ts.size();
            }
            return out;
        };
        server.packetsPerTick = 20;

        EpgStore epg;
        QVERIFY(epg.open(QStringLiteral(":memory:")));
        EpgUpdater updater(&epg);
        QSignalSpy finished(&updater, &EpgUpdater::finished);
        Stream::Options o;
        o.host = QStringLiteral("127.0.0.1");
        o.rtspPort = server.port();
        updater.start({{o, *TuneRequest::fromQuery(u"freq=570&bw=8&msys=dvbt2&plp=0"), QStringLiteral("570 MHz")}});
        QVERIFY(updater.running());
        QVERIFY(finished.wait(EpgUpdater::MaxDwellMs + 10000));
        QVERIFY(finished.first().at(0).toInt() > 5);
        QVERIFY(!updater.running());
        // Only the guide PIDs were asked for.
        QVERIFY(server.lastQuery().contains("pids=0,17,18"));
        const QDateTime at(QDate(2026, 12, 22), QTime(12, 43), QTimeZone::UTC);
        QVERIFY(epg.nowNextAt(EpgStore::serviceRef(8468, 515, 2001), at).now.isValid());
        QTRY_COMPARE(server.count("TEARDOWN"), 1);
    }

    void logoMatching()
    {
        LogoIndex index;
        index.setPaths({u"countries/germany/zdf-de.png"_s, u"countries/germany/zdf-neo-de.png"_s,
                        u"countries/germany/das-erste-de.png"_s, u"countries/germany/hd/das-erste-hd-de.png"_s,
                        u"countries/germany/pro-sieben-de.png"_s, u"countries/germany/sat-1-de.png"_s,
                        u"countries/germany/rtl-de.png"_s, u"countries/croatia/rtl-hr.png"_s,
                        u"countries/germany/ndr-de.png"_s, u"countries/germany/hr-de.png"_s,
                        u"countries/germany/pro-sieben-maxx-de.png"_s, u"countries/germany/br-fernsehen-alt-de.png"_s,
                        u"countries/germany/br-fernsehen-de.png"_s, u"countries/germany/ntv-de.png"_s,
                        u"countries/chile/tvr-cl.png"_s, u"countries/france/arte-fr.png"_s,
                        u"countries/germany/arte-de.png"_s, u"countries/france/france-3-fr.png"_s,
                        u"countries/belgium/bvn-be.png"_s, u"countries/austria/bvn-at.png"_s,
                        u"countries/international/cnn-int.png"_s, u"countries/south-africa/obsolete/zdf-za.png"_s,
                        u"misc/vod/zdf-vod.png"_s});
        QCOMPARE(index.size(), 21);

        QCOMPARE(LogoIndex::compact(u"ProSieben HD"_s), u"prosieben"_s);
        QCOMPARE(LogoIndex::compact(u"SAT.1"_s), u"sat1"_s);
        QCOMPARE(LogoIndex::compact(u"Das Erste HD"_s), u"daserste"_s);
        QCOMPARE(LogoIndex::compact(u"TVR (rum)"_s), u"tvr"_s);
        QCOMPARE(LogoIndex::compact(u"n-tv"_s), u"ntv"_s);
        QCOMPARE(LogoIndex::countryOfNetwork(8468), u"de"_s);
        QCOMPARE(LogoIndex::countryOfNetwork(1), QString());
        const QMap<QString, QString> countries = index.countries();
        QCOMPARE(countries.value(u"de"_s), u"germany"_s);
        QCOMPARE(countries.value(u"hr"_s), u"croatia"_s);
        QVERIFY(!countries.contains(u"za"_s)); // only an obsolete logo
        QVERIFY(!countries.contains(u"int"_s));
        QCOMPARE(LogoProvider::countryName(u"de"_s), u"Germany"_s);
        QCOMPARE(LogoProvider::countryName(u"uk"_s), u"United Kingdom"_s);
        QCOMPARE(LogoIndex::countryOfIso3(u"DEU"_s), u"de"_s);
        QCOMPARE(LogoIndex::countryOfIso3(u"gbr"_s), u"uk"_s);
        QCOMPARE(LogoIndex::countryOfIso3(u"XYZ"_s), QString());
        auto source = [](const char *query) {
            return LogoProvider::sourceOf(*satip::TuneRequest::fromQuery(QString::fromLatin1(query)));
        };
        QCOMPARE(source("freq=610&sr=6900&msys=dvbc&mtype=64qam"), 0);
        QCOMPARE(source("freq=538&msys=dvbt2&bw=8"), 0);
        QCOMPARE(source("src=2&freq=11494&pol=h&msys=dvbs2&sr=22000"), 2);
        QCOMPARE(source("freq=11494&pol=h&msys=dvbs&sr=22000"), 1);

        LogoIndex::Hints germany; // from the system language only
        germany.localCountry = u"de"_s;
        QCOMPARE(index.match(u"Das Erste HD"_s, germany), u"countries/germany/das-erste-de.png"_s);
        QCOMPARE(index.match(u"ProSieben"_s, germany), u"countries/germany/pro-sieben-de.png"_s);
        QCOMPARE(index.match(u"SAT.1"_s, germany), u"countries/germany/sat-1-de.png"_s);
        QCOMPARE(index.match(u"RTL"_s, germany), u"countries/germany/rtl-de.png"_s);
        QCOMPARE(index.match(u"BR Fernsehen Süd HD"_s, germany), u"countries/germany/br-fernsehen-de.png"_s);
        QCOMPARE(index.match(u"NDR FS SH HD"_s, germany), u"countries/germany/ndr-de.png"_s);
        QCOMPARE(index.match(u"hr-fernsehen HD"_s, germany), u"countries/germany/hr-de.png"_s);
        QCOMPARE(index.match(u"Pro7 MAXX HD"_s, germany), u"countries/germany/pro-sieben-maxx-de.png"_s);
        QCOMPARE(index.match(u"CNN"_s, germany), u"countries/international/cnn-int.png"_s);
        // Only a Chilean TVR and nothing says the channel is from there.
        QVERIFY(!index.match(u"TVR"_s, germany));

        // A German list on a device set to another country: the list says
        // where its channels are from, by the names that fit one country.
        const QStringList german{u"Das Erste HD"_s, u"ProSieben"_s, u"SAT.1"_s, u"RTL"_s, u"n-tv"_s, u"TVR"_s};
        QCOMPARE(index.dominantCountry(german), u"de"_s);
        QCOMPARE(index.dominantCountry({u"Das Erste"_s, u"ProSieben"_s}), QString());
        QCOMPARE(index.dominantCountry({u"Das Erste"_s, u"ProSieben"_s, u"SAT.1"_s, u"TVR"_s, u"BVN"_s,
                                        u"France 3"_s, u"arte"_s}),
                 u"de"_s);
        QCOMPARE(index.dominantCountry({u"Das Erste"_s, u"ProSieben"_s, u"SAT.1"_s, u"TVR"_s, u"France 3"_s,
                                        u"n-tv"_s, u"TVR"_s, u"TVR"_s, u"TVR"_s}),
                 QString());
        Channel rtl;
        rtl.name = rtl.originalName = u"RTL"_s;
        LogoIndex::Hints abroad = LogoIndex::hintsFor(rtl, u"US"_s);
        QVERIFY(!index.match(u"RTL"_s, abroad));
        // The list's country replaces the device's.
        abroad = LogoIndex::hintsFor(rtl, u"US"_s, index.dominantCountry(german));
        QCOMPARE(abroad.localCountry, u"de"_s);
        QCOMPARE(index.match(u"RTL"_s, abroad), u"countries/germany/rtl-de.png"_s);
        QCOMPARE(index.match(u"Das Erste HD"_s, abroad), u"countries/germany/das-erste-de.png"_s);
        QVERIFY(!index.match(u"TVR"_s, abroad));

        // What the broadcast says wins over the system language.
        LogoIndex::Hints croatian = germany;
        croatian.countries = {{u"hr"_s, 40}};
        QCOMPARE(index.match(u"RTL"_s, croatian), u"countries/croatia/rtl-hr.png"_s);
        LogoIndex::Hints romanian = germany;
        romanian.countries = {{u"ro"_s, 40}};
        QVERIFY(!index.match(u"TVR (rum)"_s, romanian));
        LogoIndex::Hints french = germany;
        for (const QString &c : LogoIndex::countriesOfLanguage(u"fre"_s))
            french.countries[c] = 40;
        QCOMPARE(index.match(u"arte"_s, french), u"countries/france/arte-fr.png"_s);
        QCOMPARE(index.match(u"France 3 (fre)"_s, french), u"countries/france/france-3-fr.png"_s);
        LogoIndex::Hints dutch = germany;
        for (const QString &c : LogoIndex::countriesOfLanguage(u"dut"_s))
            dutch.countries[c] = 40;
        QCOMPARE(index.match(u"BVN (dut)"_s, dutch), u"countries/belgium/bvn-be.png"_s);
        // A word dropped from a name with hints must still fit the country.
        QVERIFY(!index.match(u"RTL Nitro"_s, romanian));

        // Hints from a channel: network ID and audio language.
        ChannelStore store;
        auto s = service(1, u"ZDF HD"_s);
        s.audio = {ScanStream{100, u"AC-3"_s, u"deu"_s, false}};
        store.mergeScan(scan({s}));
        const auto hints = LogoIndex::hintsFor(store.channels[0], u"DE"_s);
        QCOMPARE(hints.localCountry, u"de"_s);
        QCOMPARE(hints.countries.value(u"de"_s), 100);
        QCOMPARE(hints.countries.value(u"at"_s), 40);

        const auto list = index.candidates(u"ZDF"_s, germany);
        QCOMPARE(list.first().path, u"countries/germany/zdf-de.png"_s);
        QVERIFY(index.search(u"erste"_s).contains(u"countries/germany/das-erste-de.png"_s));
        QCOMPARE(LogoProvider::remoteUrl(u"countries/germany/zdf-de.png"_s),
                 u"https://raw.githubusercontent.com/tv-logo/tv-logos/main/countries/germany/zdf-de.png"_s);

        // The choice by hand is kept in the list and survives a new scan.
        store.channels[0].logo = u"none"_s;
        store.mergeScan(scan({s}));
        QCOMPARE(store.channels[0].logo, u"none"_s);
        QCOMPARE(ChannelStore::fromJson(store.toJson())->channels[0].logo, u"none"_s);
    }

    void sorting()
    {
        ChannelStore store;
        store.mergeScan(scan({service(1, "zdf"), service(2, "ARD", ScanService::Kind::Tv, 1), service(3, "Bayern 3", ScanService::Kind::Radio),
                              service(4, "arte")}));
        store.sortByName();
        QCOMPARE(names(store), (QStringList{"ARD", "arte", "zdf", "Bayern 3"}));
        store.sortByLcn();
        QCOMPARE(names(store).first(), QStringLiteral("ARD"));
    }
};

QTEST_GUILESS_MAIN(TestChannelStore)
#include "tst_channelstore.moc"
