// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "fakeserver.h"
#include "recorder.h"
#include "streambroker.h"

#include <source.h>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

using namespace satip;

namespace {

TuneRequest tune(double freq, QList<quint16> pids)
{
    TuneRequest r;
    r.freq = freq;
    r.msys = DeliverySystem::DvbC;
    r.mtype = Modulation::Qam256;
    r.sr = 6900;
    r.pids = PidList::of(std::move(pids));
    return r;
}

// Packets of PIDs 0, 100, 200 and 300 in turn.
QByteArray packets(int count)
{
    static int n = 0;
    static const quint16 pids[] = {0, 100, 200, 300};
    QByteArray out;
    for (int i = 0; i < count; ++i) {
        QByteArray p(188, '\xff');
        const quint16 pid = pids[n % 4];
        p[0] = 0x47;
        p[1] = char(pid >> 8);
        p[2] = char(pid & 0xff);
        p[3] = char(0x10 | (n / 4 & 0x0f)); // the continuity counter
        p[4] = char(n / 64);
        ++n;
        out += p;
    }
    return out;
}

// The same, with every packet twice.
QByteArray doubledPackets(int count)
{
    QByteArray out;
    for (int i = 0; i < count / 2; ++i) {
        const QByteArray p = packets(1);
        out += p + p;
    }
    return out;
}

QSet<quint16> pidsIn(const QByteArray &ts)
{
    QSet<quint16> set;
    for (qsizetype i = 0; i + 188 <= ts.size(); i += 188)
        set << quint16((uchar(ts[i + 1]) & 0x1f) << 8 | uchar(ts[i + 2]));
    return set;
}

QList<quint16> queryPids(const QByteArray &uri)
{
    const QUrlQuery q(QString::fromLatin1(uri.mid(uri.indexOf('?') + 1)));
    QList<quint16> list;
    for (const QString &p : q.queryItemValue(QStringLiteral("pids")).split(u',', Qt::SkipEmptyParts))
        list << p.toUShort();
    return list;
}

bool waitFor(const std::function<bool()> &condition, int timeoutMs = 3000)
{
    QDeadlineTimer deadline(timeoutMs);
    while (!condition() && !deadline.hasExpired())
        QTest::qWait(10);
    return condition();
}

}

class TestRecording : public QObject
{
    Q_OBJECT

    Stream::Options options(const FakeRtspServer &server)
    {
        Stream::Options o;
        o.host = QStringLiteral("127.0.0.1");
        o.rtspPort = server.port();
        o.requestTimeoutMs = 1000;
        o.deadAfterMs = 500;
        o.busyRetries = 2;
        o.busyRetryDelayMs = 50;
        return o;
    }

private slots:
    void initTestCase()
    {
        // Settings of its own, apart from the app's.
        QCoreApplication::setOrganizationName(QStringLiteral("qsatip-tests"));
        qRegisterMetaType<satip::Error>();
        qRegisterMetaType<satip::SignalStatus>();
        qRegisterMetaType<satip::Stream::State>();
    }

    // A session the app left on the server when it was killed ends at the next
    // start, before a new one is set up.
    void sessionLeftBehind()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("sessions.json"));
        const QString copy = dir.filePath(QStringLiteral("copy.json"));
        FakeRtspServer server;
        QByteArray session;
        {
            StreamBroker broker(nullptr, path);
            StreamLease *a = broker.acquire(options(server), tune(610, {0, 100}), QStringLiteral("A"));
            QVERIFY(waitFor([a] { return a->isReady(); }));
            session = a->stream()->sessionId();
            QVERIFY(QFile::copy(path, copy));
            // A second copy of the app leaves the sessions of the first alone.
            StreamBroker other(nullptr, path);
            QTest::qWait(200);
            QCOMPARE(server.count("TEARDOWN"), 0);
            // Ended the normal way, nothing is left.
            broker.release(a);
            QVERIFY(waitFor([&path] { return !QFile::exists(path); }));
            QCOMPARE(server.count("TEARDOWN"), 1);
        }

        QVERIFY(QFile::rename(copy, path));
        server.requests.clear();
        StreamBroker broker(nullptr, path);
        StreamLease *b = broker.acquire(options(server), tune(626, {0, 100}), QStringLiteral("B"));
        QVERIFY(waitFor([b] { return b->isReady(); }));
        QCOMPARE(server.requests[0].method, QByteArray("TEARDOWN"));
        QCOMPARE(server.requests[0].session, session);
        QVERIFY(server.requests[0].uri.endsWith("/stream=7"));
        QCOMPARE(server.requests[1].method, QByteArray("SETUP"));
        QCOMPARE(server.count("TEARDOWN"), 1);
    }

    // A server that sends each packet twice: the copies go.
    void duplicatePackets()
    {
        FakeRtspServer server;
        server.tsSource = [](const QByteArray &, int count) { return doubledPackets(count); };
        StreamBroker broker;
        StreamLease *a = broker.acquire(options(server), tune(610, {0, 100}), QStringLiteral("A"));
        QVERIFY(waitFor([a] { return a->isReady(); }));
        a->buffer()->clear();
        QTest::qWait(300);
        const QByteArray ts = a->buffer()->readAll();
        QVERIFY(ts.size() > 188 * 20);
        for (qsizetype i = 188; i + 188 <= ts.size(); i += 188)
            QVERIFY(ts.mid(i, 188) != ts.mid(i - 188, 188));
        QVERIFY(a->buffer()->pidStatistics().size() > 0);
        for (const satip::TsPidStatistics &st : a->buffer()->pidStatistics())
            QCOMPARE(st.continuityErrors, quint64(0));
    }

    // Two users of one transponder share a session and get only their PIDs.
    void sharedSession()
    {
        FakeRtspServer server;
        server.tsSource = [](const QByteArray &, int count) { return packets(count); };
        StreamBroker broker;
        StreamLease *a = broker.acquire(options(server), tune(610, {0, 100}), QStringLiteral("A"));
        QVERIFY(waitFor([a] { return a->isReady(); }));
        StreamLease *b = broker.acquire(options(server), tune(610, {0, 200}), QStringLiteral("B"));
        QVERIFY(waitFor([b] { return b->isReady(); }));
        QCOMPARE(broker.sessionCount(), 1);
        QCOMPARE(server.count("SETUP"), 1);
        QCOMPARE(queryPids(server.requests.last().uri), (QList<quint16>{0, 100, 200}));

        a->buffer()->clear();
        b->buffer()->clear();
        QTest::qWait(200);
        QCOMPARE(pidsIn(a->buffer()->readAll()), (QSet<quint16>{0, 100}));
        QCOMPARE(pidsIn(b->buffer()->readAll()), (QSet<quint16>{0, 200}));
        QCOMPARE(broker.holders(QStringLiteral("127.0.0.1")), (QStringList{QStringLiteral("A"), QStringLiteral("B")}));

        // One leaves: its PIDs go, the session stays.
        broker.release(a);
        QVERIFY(waitFor([&server] { return queryPids(server.requests.last().uri) == QList<quint16>{0, 200}; }));
        QCOMPARE(server.count("TEARDOWN"), 0);
        broker.release(b);
        QVERIFY(waitFor([&server] { return server.count("TEARDOWN") == 1; }));
        QCOMPARE(broker.sessionCount(), 0);
    }

    // Another transponder: a new session, set up only once the server has
    // answered the TEARDOWN of the old one. Its tuner would be in use else.
    void replaceSetsUpAgain()
    {
        FakeRtspServer server;
        server.tsSource = [](const QByteArray &, int count) { return packets(count); };
        server.teardownDelayMs = 500;
        StreamBroker broker;
        StreamLease *a = broker.acquire(options(server), tune(610, {0, 100}), QStringLiteral("Live TV"));
        QVERIFY(waitFor([a] { return a->isReady(); }));
        StreamLease *b = broker.acquire(options(server), tune(618, {0, 100}), QStringLiteral("Live TV"), a);
        QVERIFY(waitFor([&server] { return server.count("TEARDOWN") == 1; }));
        QTest::qWait(300);
        QCOMPARE(server.count("SETUP"), 1);
        QVERIFY(waitFor([b] { return b->isReady(); }));
        QCOMPARE(server.count("SETUP"), 2);
        QCOMPARE(server.count("TEARDOWN"), 1);
        QVERIFY(server.lastQuery().contains("freq=618"));
        QCOMPARE(broker.sessionCount(), 1);

        // Another channel of the same transponder keeps the session.
        StreamLease *c = broker.acquire(options(server), tune(618, {0, 200}), QStringLiteral("Live TV"), b);
        QVERIFY(waitFor([c] { return c->isReady(); }));
        QCOMPARE(server.count("SETUP"), 2);
        QCOMPARE(server.count("TEARDOWN"), 1);
    }

    // Several changes while the first session is still being closed: only
    // the last one is set up.
    void quickChanges()
    {
        FakeRtspServer server;
        server.teardownDelayMs = 500;
        StreamBroker broker;
        StreamLease *a = broker.acquire(options(server), tune(610, {0, 100}), QStringLiteral("Live TV"));
        QVERIFY(waitFor([a] { return a->isReady(); }));
        for (double freq : {618, 626, 634})
            a = broker.acquire(options(server), tune(freq, {0, 100}), QStringLiteral("Live TV"), a);
        QVERIFY(waitFor([a] { return a->isReady(); }));
        QCOMPARE(server.count("SETUP"), 2);
        QVERIFY(server.lastQuery().contains("freq=634"));
        QCOMPARE(broker.sessionCount(), 1);
    }

    // Zapping within a transponder before the session plays keeps the session.
    void replaceWhileOpening()
    {
        FakeRtspServer server;
        server.tsSource = [](const QByteArray &, int count) { return packets(count); };
        StreamBroker broker;
        StreamLease *first = broker.acquire(options(server), tune(610, {0, 100}), QStringLiteral("Live TV"));
        StreamLease *second = broker.acquire(options(server), tune(610, {0, 200}), QStringLiteral("Live TV"), first);
        QVERIFY(waitFor([second] { return second->isReady(); }));
        QCOMPARE(broker.sessionCount(), 1);
        QCOMPARE(server.count("TEARDOWN"), 0);
        QVERIFY(second->stream());
        const auto played = [&server] {
            for (const auto &r : server.requests) {
                if (r.method == "PLAY" && queryPids(r.uri) == QList<quint16>{0, 200})
                    return true;
            }
            return false;
        };
        QVERIFY(waitFor(played));
        QCOMPARE(server.count("SETUP"), 1);
    }

    // The first server has no free tuner: the second one takes the session,
    // and a second user of the transponder joins it there.
    void otherServer()
    {
        FakeRtspServer busy, free;
        busy.busySetups = 100;
        free.tsSource = [](const QByteArray &, int count) { return packets(count); };
        StreamBroker broker;
        const QList<Stream::Options> both{options(busy), options(free)};
        StreamLease *a = broker.acquire(both, tune(610, {0, 100}), QStringLiteral("A"));
        QVERIFY(waitFor([a] { return a->isReady(); }, 5000));
        QCOMPARE(a->stream()->options().rtspPort, free.port());
        QCOMPARE(free.count("SETUP"), 1);
        QVERIFY(busy.count("SETUP") >= 1);

        StreamLease *b = broker.acquire(both, tune(610, {0, 200}), QStringLiteral("B"));
        QVERIFY(waitFor([b] { return b->isReady(); }));
        QCOMPARE(broker.sessionCount(), 1);
        QCOMPARE(free.count("SETUP"), 1);
        QCOMPARE(b->stream(), a->stream());
    }

    // Nowhere free: the lease fails once all servers were tried.
    void noServerFree()
    {
        FakeRtspServer one, two;
        one.busySetups = two.busySetups = 100;
        StreamBroker broker;
        StreamLease *a = broker.acquire({options(one), options(two)}, tune(610, {0}), QStringLiteral("A"));
        QSignalSpy failed(a, &StreamLease::failed);
        QVERIFY(failed.wait(5000));
        QCOMPARE(failed.first().first().value<Error>().kind, Error::Kind::ServiceUnavailable);
        QVERIFY(one.count("SETUP") >= 1);
        QVERIFY(two.count("SETUP") >= 1);
    }

    // The same channel again after it failed: a new session, not the dead one.
    void againAfterFailure()
    {
        FakeRtspServer server;
        server.busySetups = 100;
        StreamBroker broker;
        StreamLease *a = broker.acquire(options(server), tune(610, {0, 100}), QStringLiteral("Live TV"));
        QSignalSpy failed(a, &StreamLease::failed);
        QVERIFY(failed.wait(6000));
        server.busySetups = 0;
        // Someone else on that transponder, while the failed one is still there.
        StreamLease *other = broker.acquire(options(server), tune(610, {0, 200}), QStringLiteral("B"));
        QVERIFY(waitFor([other] { return other->isReady(); }));
        broker.release(other);
        StreamLease *b = broker.acquire(options(server), tune(610, {0, 100}), QStringLiteral("Live TV"), a);
        QVERIFY(waitFor([b] { return b->isReady(); }));
        QCOMPARE(broker.sessionCount(), 1);
    }

    void pinnedFrontend()
    {
        FakeRtspServer server;
        StreamBroker broker;
        broker.setPinnedFrontend(QStringLiteral("127.0.0.1"), 2);
        StreamLease *a = broker.acquire(options(server), tune(610, {0}), QStringLiteral("A"));
        QVERIFY(waitFor([a] { return a->isReady(); }));
        QVERIFY(server.requests.first().uri.contains("fe=2"));
    }

    void recordAndStop()
    {
        FakeRtspServer server;
        server.tsSource = [](const QByteArray &, int count) { return packets(count); };
        StreamBroker broker;
        QTemporaryDir dir;
        const Stream::Options o = options(server);
        Recorder recorder(&broker, [o](const QString &) {
            return std::optional<RecordingSource>(RecordingSource{o, {}, tune(610, {100}), QStringLiteral("Das Erste")});
        }, QString());
        recorder.setFolder(dir.path());
        const QDateTime now = QDateTime::currentDateTimeUtc();
        QVERIFY(recorder.schedule(QStringLiteral("dvb:1"), QStringLiteral("Das Erste"), QStringLiteral("Tagesschau"),
                                  QString(), now.addSecs(3600), now.addSecs(4000)).size() > 0);
        // Another one on the same channel at the same time is refused.
        QVERIFY(recorder.schedule(QStringLiteral("dvb:1"), QStringLiteral("Das Erste"), QStringLiteral("x"),
                                  QString(), now.addSecs(3700), now.addSecs(3800)).isEmpty());
        const QString id = recorder.schedule(QStringLiteral("dvb:1"), QStringLiteral("Das Erste"),
                                             QStringLiteral("Wetter"), QString(), now, now.addSecs(600));
        QVERIFY(!id.isEmpty());
        recorder.check();
        QCOMPARE(recorder.activeCount(), 1);
        QVERIFY(waitFor([&recorder] { return recorder.list().last().bytes > 188 * 50; }));
        // The recording asks for PAT and SDT besides the service.
        const auto setup = std::find_if(server.requests.cbegin(), server.requests.cend(),
                                        [](const FakeRtspServer::Request &r) { return r.method == "SETUP"; });
        QVERIFY(setup != server.requests.cend());
        QCOMPARE(queryPids(setup->uri), (QList<quint16>{0, 17, 100}));
        recorder.stop(id);
        QCOMPARE(recorder.activeCount(), 0);
        const Recording &r = recorder.list().last();
        QCOMPARE(r.state, Recording::State::Done);
        QVERIFY(r.file.endsWith(QStringLiteral("Das Erste - Wetter - ") + now.toLocalTime().toString(u"yyyy-MM-dd HHmm") + QStringLiteral(".ts")));
        {
            // Closed again before the rename below: Windows can't rename an open file.
            QFile f(r.file);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(pidsIn(f.readAll()), (QSet<quint16>{0, 100}));
        }
        QVERIFY(QFile::exists(r.file + QStringLiteral(".json")));
        QVERIFY(waitFor([&server] { return server.count("TEARDOWN") == 1; }));

        // The planned one in an hour: still planned; then it ends without the app.
        recorder.check(now.addSecs(5000));
        QCOMPARE(recorder.list().first().state, Recording::State::Missed);

        QVERIFY(recorder.rename(id, QStringLiteral("Weather")));
        QVERIFY(recorder.list().last().file.endsWith(QStringLiteral("/Weather.ts")));
        QVERIFY(QFile::exists(recorder.list().last().file));
        recorder.remove(id, true);
        QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("Weather.ts"))));
        QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("Weather.ts.json"))));
    }

    // A recording whose folder moved is found by its name in the recording
    // folder; on iOS the app's container changes with updates.
    void movedFolder()
    {
        QTemporaryDir dir;
        QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("now"))));
        {
            QFile f(dir.filePath(QStringLiteral("now/Show.ts")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
        }
        const QString store = dir.filePath(QStringLiteral("recordings.json"));
        {
            QFile f(store);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(R"([{"id": "a", "channel": "C", "title": "Show", "start": "2026-01-01T10:00:00Z",
                         "end": "2026-01-01T11:00:00Z", "state": "done", "file": "/gone/before/Show.ts", "bytes": 1}])");
        }
        QSettings settings;
        settings.setValue(QStringLiteral("recording/folder"), dir.filePath(QStringLiteral("now")));
        StreamBroker broker;
        Recorder recorder(&broker, [](const QString &) { return std::optional<RecordingSource>(); }, store);
        settings.remove(QStringLiteral("recording"));
        QCOMPARE(recorder.list().size(), 1);
        QCOMPARE(recorder.list().first().file, dir.filePath(QStringLiteral("now/Show.ts")));
    }

    // Just started, the server is not known yet: the recording waits for it.
    void serverFoundLater()
    {
        FakeRtspServer server;
        server.tsSource = [](const QByteArray &, int count) { return packets(count); };
        StreamBroker broker;
        QTemporaryDir dir;
        std::optional<RecordingSource> source;
        Recorder recorder(&broker, [&source](const QString &) { return source; }, QString());
        recorder.setFolder(dir.path());
        const QDateTime now = QDateTime::currentDateTimeUtc();
        const QString id = recorder.schedule(QStringLiteral("dvb:1"), QStringLiteral("Das Erste"), QStringLiteral("News"),
                                             QString(), now, now.addSecs(600));
        QCOMPARE(recorder.nextStart(), recorder.list().first().recordFrom());
        recorder.check();
        QVERIFY(!recorder.nextStart().isValid());
        QCOMPARE(recorder.list().first().state, Recording::State::Recording);
        QVERIFY(recorder.recordings().first().toMap().value(QStringLiteral("waiting")).toBool());
        source = RecordingSource{options(server), {}, tune(610, {100}), QStringLiteral("Das Erste")};
        recorder.check(now.addSecs(10));
        QVERIFY(waitFor([&recorder] { return recorder.list().first().bytes > 0; }));
        QVERIFY(recorder.list().first().error.isEmpty());
        recorder.stop(id);
        QCOMPARE(recorder.list().first().state, Recording::State::Done);
    }

    // The app was killed while recording: it goes on, in the same file or in a
    // new one when the drive is gone.
    void goesOnAfterKill()
    {
        FakeRtspServer server;
        server.tsSource = [](const QByteArray &, int count) { return packets(count); };
        const Stream::Options o = options(server);
        QTemporaryDir dir;
        const QString kept = dir.filePath(QStringLiteral("Kept.ts"));
        {
            QFile f(kept);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(packets(10));
        }
        const QDateTime now = QDateTime::currentDateTimeUtc();
        auto item = [&now](const QString &id, const QString &file) {
            return QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("channelKey"), id},
                               {QStringLiteral("channel"), QStringLiteral("C")}, {QStringLiteral("title"), id},
                               {QStringLiteral("start"), now.addSecs(-60).toString(Qt::ISODate)},
                               {QStringLiteral("end"), now.addSecs(600).toString(Qt::ISODate)},
                               {QStringLiteral("state"), QStringLiteral("recording")}, {QStringLiteral("file"), file}};
        };
        const QString store = dir.filePath(QStringLiteral("recordings.json"));
        {
            QFile f(store);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QJsonDocument(QJsonArray{item(QStringLiteral("Kept"), kept),
                                             item(QStringLiteral("Lost"), dir.filePath(QStringLiteral("Kept.ts/Lost.ts")))})
                        .toJson());
        }
        QSettings settings;
        settings.setValue(QStringLiteral("recording/folder"), dir.path());
        StreamBroker broker;
        Recorder recorder(&broker, [o](const QString &) {
            return std::optional<RecordingSource>(RecordingSource{o, {}, tune(610, {100}), QStringLiteral("C")});
        }, store);
        settings.remove(QStringLiteral("recording"));
        QCOMPARE(recorder.activeCount(), 2);
        QVERIFY(waitFor([&recorder] { return recorder.list().size() == 3 && recorder.list().last().bytes > 0; }));
        QVERIFY(waitFor([&recorder] { return recorder.list().first().bytes > 188 * 10; }));
        QCOMPARE(recorder.list().first().file, kept);
        QCOMPARE(recorder.list().at(1).state, Recording::State::Done);
        QCOMPARE(recorder.list().last().title, QStringLiteral("Lost (2)"));
        QVERIFY(QFile::exists(recorder.list().last().file));
    }

    // At the drive's limit it goes on in another file: nothing is lost, it plays
    // as one, and is renamed and deleted as one.
    void severalFiles()
    {
        FakeRtspServer server;
        QByteArray sent;
        server.tsSource = [&sent](const QByteArray &, int count) {
            const QByteArray p = packets(count);
            sent += p;
            return p;
        };
        StreamBroker broker;
        QTemporaryDir dir;
        const Stream::Options o = options(server);
        Recorder recorder(&broker, [o](const QString &) {
            return std::optional<RecordingSource>(RecordingSource{o, {}, tune(610, {100, 200, 300}), QStringLiteral("C")});
        }, QString());
        recorder.setFolder(dir.path());
        recorder.setFileLimit(10001); // in the middle of a packet
        const QDateTime now = QDateTime::currentDateTimeUtc();
        const QString id = recorder.schedule(QStringLiteral("dvb:1"), QStringLiteral("C"), QStringLiteral("Long"),
                                             QString(), now, now.addSecs(600));
        recorder.check();
        QVERIFY(waitFor([&recorder] { return recorder.list().first().bytes > 5000; }));
        auto readAll = [](FileSource &source, QByteArray &out) {
            uint8_t buffer[3000];
            for (int n; (n = source.read(buffer, sizeof buffer, 10)) > 0;)
                out.append(reinterpret_cast<char *>(buffer), n);
        };
        // Played while it still runs.
        const std::string first = recorder.list().first().file.toStdString();
        auto running = std::make_unique<FileSource>(first, true);
        QByteArray played;
        QVERIFY(waitFor([&] {
            readAll(*running, played);
            return recorder.list().first().bytes > 35000;
        }, 10000));
        recorder.stop(id);
        readAll(*running, played);
        running.reset(); // Windows can't delete open files
        QCOMPARE(recorder.list().size(), 1);
        const Recording &r = recorder.list().first();
        QVERIFY(QFile::exists(QString::fromStdString(partPath(first, 4))));
        QCOMPARE(QFileInfo(r.file).size(), 10001);
        QCOMPARE(played.size(), r.bytes);
        QCOMPARE(played.size() % 188, 0);
        QVERIFY(sent.contains(played));

        QVERIFY(recorder.rename(id, QStringLiteral("Short")));
        QVERIFY(!QFile::exists(QString::fromStdString(partPath(first, 2))));
        {
            FileSource source(r.file.toStdString(), false);
            QCOMPARE(source.size(), r.bytes);
            QByteArray all;
            readAll(source, all);
            QVERIFY(all == played);
            // Back into the second file, over the end of it.
            source.seek(19000);
            uint8_t buffer[2000];
            int n = 0;
            while (n < 2000)
                n += source.read(buffer + n, 2000 - n, 10);
            QCOMPARE(QByteArray(reinterpret_cast<char *>(buffer), 2000), played.mid(19000, 2000));
        }
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), QDir(dir.path()).entryList({QStringLiteral("Short*")}).size());

        // A copy takes its place, but only a complete one.
        QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("other"))));
        const QString copy = dir.filePath(QStringLiteral("other/Copy.ts"));
        QFile f(copy);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(played.chopped(1));
        f.flush();
        QVERIFY(!recorder.moved(id, copy));
        QVERIFY(QFile::exists(recorder.list().first().file));
        f.write(played.right(1));
        f.close();
        QVERIFY(recorder.copied(id, copy));
        QCOMPARE(recorder.list().size(), 2);
        recorder.remove(recorder.list().last().id, false);
        QVERIFY(recorder.moved(id, copy));
        QCOMPARE(recorder.list().first().file, copy);
        QVERIFY(QDir(dir.path()).entryList(QDir::Files).isEmpty());
        recorder.remove(id, true);
        QVERIFY(QDir(dir.filePath(QStringLiteral("other"))).entryList(QDir::Files).isEmpty());
    }

    // With the only tuner on another transponder, the recording reports who holds it.
    void tunerConflict()
    {
        FakeRtspServer server;
        server.tsSource = [](const QByteArray &, int count) { return packets(count); };
        StreamBroker broker;
        StreamLease *live = broker.acquire(options(server), tune(610, {0, 100}), QStringLiteral("Live TV"));
        QVERIFY(waitFor([live] { return live->isReady(); }));

        server.busySetups = 100;
        QTemporaryDir dir;
        const Stream::Options o = options(server);
        Recorder recorder(&broker, [o](const QString &) {
            return std::optional<RecordingSource>(RecordingSource{o, {}, tune(626, {300}), QStringLiteral("arte")});
        }, QString());
        recorder.setFolder(dir.path());
        QSignalSpy conflict(&recorder, &Recorder::conflict);
        const QDateTime now = QDateTime::currentDateTimeUtc();
        const QString id = recorder.schedule(QStringLiteral("dvb:2"), QStringLiteral("arte"), QStringLiteral("Doku"),
                                             QString(), now, now.addSecs(600));
        recorder.check();
        QVERIFY(conflict.wait(3000));
        QCOMPARE(conflict.first().at(0).toString(), id);
        QCOMPARE(conflict.first().at(2).toStringList(), QStringList{QStringLiteral("Live TV")});
        QCOMPARE(recorder.list().last().state, Recording::State::Recording);
        QVERIFY(recorder.recordings().first().toMap().value(QStringLiteral("waiting")).toBool());

        // Live TV stops; the retry gets the tuner.
        broker.release(live);
        server.busySetups = 0;
        QVERIFY(waitFor([&server] { return server.count("TEARDOWN") == 1; }));
        recorder.retry(id);
        QVERIFY(waitFor([&recorder] { return recorder.list().last().bytes > 0; }));
        QCOMPARE(conflict.size(), 1);
        recorder.stop(id);
        QCOMPARE(recorder.list().last().state, Recording::State::Done);
    }
};

QTEST_GUILESS_MAIN(TestRecording)
#include "tst_recording.moc"
