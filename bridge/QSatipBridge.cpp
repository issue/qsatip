// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "QSatipBridge.h"

#include "channelmodel.h"
#include "epgupdater.h"
#include "logos.h"
#include "recorder.h"
#include "scancontroller.h"
#include "signalfinder.h"
#include "player.h" // for TvController's QPointer
#include "servermodel.h"
#include "tvcontroller.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QMetaEnum>
#include <QPointer>
#include <QSettings>
#include <QTimer>
#include <QtPlugin>

#include <satip/teletext.h>
#include <satip/tsbuffer.h>

#include <cctype>
#include <deque>
#include <mutex>
#include <utility>

// A static Qt, as on iOS, links its plugins into the app.
#ifdef QT_STATIC
Q_IMPORT_PLUGIN(QSQLiteDriverPlugin)
Q_IMPORT_PLUGIN(QSecureTransportBackend)
#endif

// The core is a static library outside CMake here, so its resources need
// this. Q_INIT_RESOURCE can't be used inside a namespace.
static void initResources()
{
    Q_INIT_RESOURCE(scan_tables);
}

namespace qsatip {

namespace {

struct Core
{
    ChangeHandler handler = nullptr;
    void *context = nullptr;
    QCoreApplication *app = nullptr;
    TvController *tv = nullptr;
    StreamHandler streamHandler = nullptr;
    void *streamContext = nullptr;
    bool videoRunning = false;
    bool paused = false;
    QTimer notifyTimer;
    int pending = 0;

    // Several changes in one go become one call.
    void changed(int what)
    {
        pending |= what;
        if (!notifyTimer.isActive())
            notifyTimer.start();
    }
};

Core &core()
{
    static Core c;
    return c;
}

std::string str(const QString &s)
{
    return s.toStdString();
}

}

namespace {

std::mutex logMutex;
std::deque<std::string> logLines;
QtMessageHandler defaultHandler = nullptr;

void keepLog(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    static const char *const names[] = {"debug", "warning", "critical", "fatal", "info"};
    const QString line = QStringLiteral("%1 %2 %3: %4")
                             .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz")),
                                  QLatin1String(names[qBound(0, int(type), 4)]),
                                  QLatin1String(context.category ? context.category : "default"), message);
    {
        std::lock_guard lock(logMutex);
        logLines.push_back(line.toStdString());
        while (logLines.size() > 2000)
            logLines.pop_front();
    }
    if (defaultHandler)
        defaultHandler(type, context, message);
}

}

LogoState logoState()
{
    LogoState s;
    if (!core().tv)
        return s;
    LogoProvider *l = core().tv->logos();
    s.enabled = l->enabled();
    s.ready = l->ready();
    s.count = l->logoCount();
    s.status = str(l->status());
    s.country = str(l->country());
    s.automaticCountry = str(l->automaticCountry());
    s.automaticCountryName = str(LogoProvider::countryName(l->automaticCountry()));
    return s;
}

std::vector<LogoCountry> logoCountries()
{
    std::vector<LogoCountry> list;
    if (!core().tv)
        return list;
    for (const QVariant &v : core().tv->logos()->countries()) {
        const QVariantMap m = v.toMap();
        list.push_back({str(m.value(QStringLiteral("code")).toString()), str(m.value(QStringLiteral("name")).toString())});
    }
    return list;
}

void setLogoCountry(const std::string &code)
{
    if (core().tv)
        core().tv->logos()->setCountry(QString::fromStdString(code));
}

void setLogosEnabled(bool enabled)
{
    if (core().tv)
        core().tv->logos()->setEnabled(enabled);
}

void reloadLogos()
{
    if (core().tv)
        core().tv->logos()->clearCache();
}

static std::vector<LogoChoice> logoChoices(const QVariantList &items)
{
    std::vector<LogoChoice> list;
    for (const QVariant &v : items) {
        const QVariantMap m = v.toMap();
        list.push_back({str(m.value(QStringLiteral("path")).toString()), str(m.value(QStringLiteral("url")).toString()),
                        str(m.value(QStringLiteral("country")).toString())});
    }
    return list;
}

std::vector<LogoChoice> logoCandidates(int channelIndex)
{
    return core().tv ? logoChoices(core().tv->channels()->logoCandidates(channelIndex)) : std::vector<LogoChoice>{};
}

std::vector<LogoChoice> searchLogos(const std::string &text)
{
    return core().tv ? logoChoices(core().tv->logos()->search(QString::fromStdString(text))) : std::vector<LogoChoice>{};
}

std::string channelLogo(int channelIndex)
{
    return core().tv ? str(core().tv->channels()->logoChoice(channelIndex)) : std::string();
}

void setChannelLogo(int channelIndex, const std::string &path)
{
    if (core().tv)
        core().tv->channels()->setLogo(channelIndex, QString::fromStdString(path));
}

std::string logText()
{
    std::lock_guard lock(logMutex);
    std::string text;
    for (const std::string &line : logLines)
        text += line + '\n';
    return text;
}

void clearLog()
{
    std::lock_guard lock(logMutex);
    logLines.clear();
}

namespace {
void applyLogRules(bool detailed)
{
    QLoggingCategory::setFilterRules(detailed ? QStringLiteral("satip.*.debug=true\nqsatip.*.debug=true")
                                              : QString());
}
}

bool detailedLog()
{
    return QSettings().value(QStringLiteral("log/debug")).toBool();
}

void setDetailedLog(bool on)
{
    QSettings().setValue(QStringLiteral("log/debug"), on);
    applyLogRules(on);
}

void start(ChangeHandler handler, void *context)
{
    Core &c = core();
    if (c.app)
        return;
    initResources();
    defaultHandler = qInstallMessageHandler(keepLog);
    c.handler = handler;
    c.context = context;

    // Qt's timers and sockets then run in the app's own run loop, so Qt
    // needs no exec() and no thread of its own.
    qputenv("QT_EVENT_DISPATCHER_CORE_FOUNDATION", "1");
    static int argc = 1;
    static char name[] = "qsatip";
    static char *argv[] = {name, nullptr};
    c.app = new QCoreApplication(argc, argv);
    // Only for the main thread. Other threads, as the one of each stream,
    // get Qt's usual dispatcher: on a device, queued calls never reached a
    // stream's thread with the Core Foundation one.
    qunsetenv("QT_EVENT_DISPATCHER_CORE_FOUNDATION");
    QCoreApplication::setApplicationName(QStringLiteral("qsatip"));
    QCoreApplication::setOrganizationName(QStringLiteral("qsatip"));
    applyLogRules(detailedLog());

    c.notifyTimer.setSingleShot(true);
    c.notifyTimer.setInterval(0);
    QObject::connect(&c.notifyTimer, &QTimer::timeout, [] {
        Core &c = core();
        const int what = std::exchange(c.pending, 0);
        if (what && c.handler)
            c.handler(c.context, what);
    });

    c.tv = new TvController(c.app);
    c.tv->setResumeLastChannel(false);
    QObject::connect(c.tv, &TvController::streamReady, [] {
        Core &c = core();
        c.videoRunning = false;
        c.paused = false;
        c.changed(StatusChanged);
        if (c.streamHandler)
            c.streamHandler(c.streamContext);
    });

    auto status = [] { core().changed(StatusChanged); };
    auto channels = [] { core().changed(ChannelsChanged | StatusChanged); };
    auto servers = [] { core().changed(ServersChanged | StatusChanged); };
    TvController *tv = c.tv;
    QObject::connect(tv, &TvController::currentServerChanged, servers);
    QObject::connect(tv, &TvController::manualServersChanged, servers);
    QObject::connect(tv, &TvController::currentChannelChanged, status);
    QObject::connect(tv, &TvController::loadingChannelsChanged, channels);
    QObject::connect(tv, &TvController::messageChanged, status);
    QObject::connect(tv, &TvController::statsChanged, status);
    QObject::connect(tv, &TvController::nowNextChanged, status);
    ServerModel *sm = tv->servers();
    QObject::connect(sm, &QAbstractItemModel::modelReset, servers);
    QObject::connect(sm, &QAbstractItemModel::rowsInserted, servers);
    QObject::connect(sm, &QAbstractItemModel::rowsRemoved, servers);
    QObject::connect(sm, &QAbstractItemModel::dataChanged, servers);
    ChannelModel *cm = tv->channels();
    QObject::connect(cm, &QAbstractItemModel::modelReset, channels);
    QObject::connect(cm, &QAbstractItemModel::rowsInserted, channels);
    QObject::connect(cm, &QAbstractItemModel::rowsRemoved, channels);
    QObject::connect(cm, &QAbstractItemModel::dataChanged, channels);
    QObject::connect(cm, &QAbstractItemModel::layoutChanged, channels);
    QObject::connect(cm, &QAbstractItemModel::rowsMoved, channels);
    QObject::connect(cm, &ChannelModel::viewChanged, channels);
    QObject::connect(cm, &ChannelModel::viewNamesChanged, channels);
    QObject::connect(cm, &ChannelModel::reorderChanged, channels);
    QObject::connect(cm, &ChannelModel::changed, channels);
    QObject::connect(tv, &TvController::recordingCurrentChanged, [] { core().changed(RecordingsChanged | StatusChanged); });
    QObject::connect(tv, &TvController::applicationsChanged, [] { core().changed(StatusChanged); });
    QObject::connect(tv->recorder(), &Recorder::folderChanged, [] { core().changed(RecordingsChanged); });
    auto logos = [] { core().changed(LogosChanged); };
    QObject::connect(tv->logos(), &LogoProvider::enabledChanged, logos);
    QObject::connect(tv->logos(), &LogoProvider::readyChanged, logos);
    QObject::connect(tv->logos(), &LogoProvider::countryChanged, logos);
    auto guide = [] { core().changed(GuideChanged); };
    QObject::connect(tv, &TvController::guideChanged, guide);
    EpgUpdater *up = tv->guideUpdate();
    QObject::connect(up, &EpgUpdater::runningChanged, guide);
    QObject::connect(up, &EpgUpdater::progressChanged, guide);
    ScanController *scan = tv->scan();
    auto scanChanged = [] { core().changed(ScanChanged); };
    QObject::connect(scan, &ScanController::stateChanged, scanChanged);
    QObject::connect(scan, &ScanController::systemsChanged, scanChanged);
    QObject::connect(scan, &ScanController::progressChanged, scanChanged);
    QObject::connect(scan, &ScanController::foundChanged, scanChanged);
    QObject::connect(scan, &ScanController::antennaChanged, scanChanged);
    QObject::connect(scan, &ScanController::detectionFinished, [scan](const QVariantMap &found) {
        for (auto it = found.begin(); it != found.end(); ++it)
            scan->setAntenna(it.key().toInt(), it.value());
    });
    QObject::connect(tv->finder(), &SignalFinder::changed, [] { core().changed(FinderChanged); });
    c.changed(ServersChanged | ChannelsChanged | StatusChanged | GuideChanged | ScanChanged | RecordingsChanged | LogosChanged
              | FinderChanged);
}

std::vector<Server> servers()
{
    std::vector<Server> list;
    const Core &c = core();
    if (!c.tv)
        return list;
    ServerModel *m = c.tv->servers();
    for (int row = 0; row < m->rowCount(); ++row) {
        const QModelIndex i = m->index(row);
        Server s;
        s.name = str(i.data(ServerModel::NameRole).toString());
        s.host = str(i.data(ServerModel::HostRole).toString());
        s.tuners = str(i.data(ServerModel::TunersRole).toString());
        s.manual = i.data(ServerModel::ManualRole).toBool();
        list.push_back(std::move(s));
    }
    return list;
}

void selectServer(int row)
{
    if (core().tv)
        core().tv->selectServer(row);
}

void addServer(const std::string &address)
{
    if (core().tv)
        core().tv->addServer(QString::fromStdString(address));
}

std::vector<std::string> manualServers()
{
    std::vector<std::string> list;
    if (core().tv) {
        for (const QString &address : core().tv->manualServers())
            list.push_back(address.toStdString());
    }
    return list;
}

void removeManualServer(const std::string &address)
{
    if (core().tv)
        core().tv->removeManualServer(QString::fromStdString(address));
}

void importServerList()
{
    if (core().tv)
        core().tv->importServerList();
}

bool askForOrder()
{
    return core().tv && core().tv->askForOrder();
}

int channelOrder()
{
    return core().tv ? core().tv->channelOrder() : 0;
}

void setChannelOrder(int order)
{
    if (core().tv)
        core().tv->setChannelOrder(order);
}

int transport()
{
    return core().tv ? core().tv->transport() : 0;
}

void setTransport(int transport)
{
    if (core().tv)
        core().tv->setTransport(transport);
}

namespace {
Channel channelItem(int index, int row)
{
    const Core &c = core();
    const ChannelModel *m = c.tv->channels();
    auto value = [m, index](int role) { return m->channelData(index, role); };
    Channel ch;
    ch.index = index;
    ch.row = row;
    ch.hidden = value(ChannelModel::HiddenRole).toBool();
    ch.renamed = value(ChannelModel::RenamedRole).toBool();
    ch.originalName = str(value(ChannelModel::OriginalNameRole).toString());
    const int favouriteCount = int(m->favouriteNames().size());
    for (int list = 0; list < favouriteCount; ++list) {
        if (m->isFavourite(index, list))
            ch.favouriteLists.push_back(list);
    }
    ch.number = value(ChannelModel::NumberRole).toInt();
    ch.name = str(value(ChannelModel::NameRole).toString());
    ch.initials = str(value(ChannelModel::InitialsRole).toString());
    ch.radio = value(ChannelModel::RadioRole).toBool();
    ch.hd = value(ChannelModel::HdRole).toBool();
    ch.scrambled = value(ChannelModel::ScrambledRole).toBool();
    ch.favourite = value(ChannelModel::FavouriteRole).toBool();
    ch.playable = value(ChannelModel::PlayableRole).toBool();
    ch.hasGuide = c.tv->hasGuide(index);
    ch.nowTitle = str(value(ChannelModel::NowTitleRole).toString());
    ch.nowProgress = value(ChannelModel::NowProgressRole).toDouble();
    ch.nextTitle = str(value(ChannelModel::NextTitleRole).toString());
    ch.logo = str(value(ChannelModel::LogoRole).toString());
    return ch;
}
}

std::vector<Channel> channels()
{
    std::vector<Channel> list;
    if (!core().tv)
        return list;
    const ChannelModel *m = core().tv->channels();
    list.reserve(m->rowCount());
    for (int row = 0; row < m->rowCount(); ++row)
        list.push_back(channelItem(m->channelOfRow(row), row));
    return list;
}

std::vector<Channel> searchChannels(const std::string &text)
{
    std::vector<Channel> list;
    if (!core().tv)
        return list;
    const ChannelModel *m = core().tv->channels();
    for (int index : m->search(QString::fromStdString(text)))
        list.push_back(channelItem(index, m->rowOfChannel(index)));
    return list;
}

void setChannelFilter(const std::string &text)
{
    if (core().tv)
        core().tv->channels()->setFilter(QString::fromStdString(text));
}

namespace {

ChannelModel *model()
{
    return core().tv ? core().tv->channels() : nullptr;
}

}

std::vector<std::string> channelViews()
{
    std::vector<std::string> names;
    if (ChannelModel *m = model()) {
        for (const QString &name : m->viewNames())
            names.push_back(str(name));
    }
    return names;
}

int channelView()
{
    ChannelModel *m = model();
    return m ? m->view() : 0;
}

void setChannelView(int view)
{
    if (ChannelModel *m = model())
        m->setView(view);
}

void setEditing(bool editing)
{
    if (ChannelModel *m = model())
        m->setEditing(editing);
}

bool canReorder()
{
    ChannelModel *m = model();
    return m && m->canReorder();
}

void moveChannel(int fromRow, int toRow)
{
    if (ChannelModel *m = model())
        m->moveRow(fromRow, toRow);
}

void renameChannel(int channelIndex, const std::string &name)
{
    if (ChannelModel *m = model())
        m->rename(channelIndex, QString::fromStdString(name));
}

void setChannelHidden(int channelIndex, bool hidden)
{
    if (ChannelModel *m = model())
        m->setHidden(channelIndex, hidden);
}

void removeChannel(int channelIndex)
{
    if (ChannelModel *m = model())
        m->removeChannel(channelIndex);
}

void sortChannelsByName()
{
    if (ChannelModel *m = model())
        m->sortByName();
}

void sortChannelsByNumber()
{
    if (ChannelModel *m = model())
        m->sortByNumber();
}

void setFavourite(int channelIndex, int list, bool favourite)
{
    if (ChannelModel *m = model())
        m->setFavourite(channelIndex, list, favourite);
}

int addFavouriteList(const std::string &name)
{
    ChannelModel *m = model();
    return m ? m->addFavouriteList(QString::fromStdString(name)) : -1;
}

void renameFavouriteList(int list, const std::string &name)
{
    if (ChannelModel *m = model())
        m->renameFavouriteList(list, QString::fromStdString(name));
}

void removeFavouriteList(int list)
{
    if (ChannelModel *m = model())
        m->removeFavouriteList(list);
}

namespace {

GuideEvent guideEvent(const QVariantMap &m)
{
    GuideEvent e;
    e.channelIndex = m.value(QStringLiteral("channelIndex"), -1).toInt();
    e.channelName = str(m.value(QStringLiteral("channelName")).toString());
    e.title = str(m.value(QStringLiteral("title")).toString());
    e.shortText = str(m.value(QStringLiteral("shortText")).toString());
    e.longText = str(m.value(QStringLiteral("longText")).toString());
    e.day = str(m.value(QStringLiteral("day")).toString());
    e.timeText = str(m.value(QStringLiteral("timeText")).toString());
    e.minutes = m.value(QStringLiteral("minutes")).toInt();
    e.genre = str(m.value(QStringLiteral("genre")).toString());
    e.age = m.value(QStringLiteral("age")).toInt();
    e.running = m.value(QStringLiteral("running")).toBool();
    e.progress = m.value(QStringLiteral("progress")).toDouble();
    e.startMs = m.value(QStringLiteral("startMs")).toDouble();
    e.endMs = m.value(QStringLiteral("endMs")).toDouble();
    return e;
}

}

std::vector<GuideEvent> guideEvents(int channelIndex)
{
    std::vector<GuideEvent> list;
    if (!core().tv)
        return list;
    const QString name = core().tv->nameOf(channelIndex);
    for (const QVariant &v : core().tv->guideEvents(channelIndex)) {
        GuideEvent e = guideEvent(v.toMap());
        e.channelIndex = channelIndex;
        e.channelName = str(name);
        list.push_back(std::move(e));
    }
    return list;
}

std::vector<GuideEvent> searchGuide(const std::string &text)
{
    std::vector<GuideEvent> list;
    if (!core().tv)
        return list;
    for (const QVariant &v : core().tv->searchGuide(QString::fromStdString(text)))
        list.push_back(guideEvent(v.toMap()));
    return list;
}

void updateGuide()
{
    if (core().tv)
        core().tv->updateGuide();
}

void cancelGuideUpdate()
{
    if (core().tv)
        core().tv->guideUpdate()->cancel();
}

GuideUpdate guideUpdate()
{
    GuideUpdate u;
    if (!core().tv)
        return u;
    const EpgUpdater *up = core().tv->guideUpdate();
    u.running = up->running();
    u.progress = up->progress();
    u.status = str(up->status());
    return u;
}

namespace {

ScanController *scanner()
{
    return core().tv ? core().tv->scan() : nullptr;
}

std::vector<ScanChoice> choices(const QVariantList &list, const QString &valueKey)
{
    std::vector<ScanChoice> out;
    for (const QVariant &v : list) {
        const QVariantMap m = v.toMap();
        out.push_back({str(m.value(valueKey).toString()), str(m.value(QStringLiteral("name")).toString())});
    }
    return out;
}

}

ScanState scanState()
{
    ScanState s;
    const ScanController *scan = scanner();
    if (!scan)
        return s;
    for (const QString &system : scan->systems())
        s.systems.push_back(str(system));
    s.running = scan->running();
    s.detecting = scan->detecting();
    s.hasResult = scan->hasResult();
    s.progress = scan->progress();
    s.status = str(scan->status());
    s.tvCount = scan->tvCount();
    s.radioCount = scan->radioCount();
    s.transponderCount = scan->transponderCount();
    for (const QString &name : scan->found())
        s.found.push_back(str(name));
    s.locked = scan->locked();
    s.signalLevel = scan->level();
    s.signalQuality = scan->quality();
    return s;
}

std::vector<ScanChoice> scanCountries(const std::string &system)
{
    const ScanController *scan = scanner();
    return scan ? choices(scan->countries(QString::fromStdString(system)), QStringLiteral("code")) : std::vector<ScanChoice>{};
}

std::vector<ScanChoice> scanRegions(const std::string &system, const std::string &country)
{
    const ScanController *scan = scanner();
    return scan ? choices(scan->regions(QString::fromStdString(system), QString::fromStdString(country)), QStringLiteral("file"))
                : std::vector<ScanChoice>{};
}

std::string scanDefaultCountry(const std::string &system)
{
    const ScanController *scan = scanner();
    return scan ? str(scan->defaultCountry(QString::fromStdString(system))) : std::string{};
}

bool startScan(const ScanOptions &o)
{
    ScanController *scan = scanner();
    if (!scan)
        return false;
    const QString system = QString::fromStdString(o.system);
    QVariantMap options;
    if (system == u"dvbt") {
        if (!o.region.empty())
            options.insert(QStringLiteral("region"), QString::fromStdString(o.region));
        else
            options.insert(QStringLiteral("vhf"), o.vhf);
    } else if (system == u"dvbc") {
        if (!o.region.empty()) {
            options.insert(QStringLiteral("region"), QString::fromStdString(o.region));
        } else {
            options.insert(QStringLiteral("frequency"), o.frequency);
            options.insert(QStringLiteral("symbolRate"), o.symbolRate);
            options.insert(QStringLiteral("modulation"), QString::fromStdString(o.modulation));
        }
    } else if (system == u"dvbs") {
        options.insert(QStringLiteral("src"), o.src);
        if (o.frequency > 0) {
            options.insert(QStringLiteral("frequency"), o.frequency);
            options.insert(QStringLiteral("polarization"), QString::fromStdString(o.polarization));
            options.insert(QStringLiteral("symbolRate"), o.symbolRate);
        }
    }
    return scan->start(system, options);
}

void cancelScan()
{
    if (ScanController *scan = scanner())
        scan->cancel();
}

void saveScan()
{
    if (ScanController *scan = scanner())
        scan->save();
}

void discardScan()
{
    if (ScanController *scan = scanner())
        scan->discard();
}

std::vector<SatellitePosition> satellitePositions()
{
    std::vector<SatellitePosition> out;
    const ScanController *scan = scanner();
    if (!scan)
        return out;
    for (const QVariant &v : scan->satellitePositions()) {
        const QVariantMap m = v.toMap();
        out.push_back({m.value(QStringLiteral("orbital")).toInt(), str(m.value(QStringLiteral("name")).toString()),
                       str(m.value(QStringLiteral("satellites")).toString())});
    }
    return out;
}

std::string positionName(int orbital)
{
    return str(ScanController::positionName(orbital));
}

std::vector<AntennaInput> antenna()
{
    std::vector<AntennaInput> out;
    const ScanController *scan = scanner();
    if (!scan)
        return out;
    for (const QVariant &v : scan->antenna()) {
        if (v.isNull())
            out.push_back({});
        else
            out.push_back({true, v.toInt()});
    }
    return out;
}

void setAntenna(int src, AntennaInput input)
{
    if (ScanController *scan = scanner())
        scan->setAntenna(src, input.used ? QVariant(input.orbital) : QVariant());
}

void setInputCount(int count)
{
    if (ScanController *scan = scanner())
        scan->setInputCount(count);
}

bool detectSatellites()
{
    ScanController *scan = scanner();
    if (!scan)
        return false;
    QVariantList inputs;
    for (int src = 1; src <= int(scan->antenna().size()); ++src)
        inputs << src;
    return scan->detectSatellites(inputs);
}

FinderState finderState()
{
    FinderState s;
    const SignalFinder *finder = core().tv ? core().tv->finder() : nullptr;
    if (!finder || !finder->running())
        return s;
    s.running = true;
    s.checking = finder->checking();
    s.checkProgress = finder->checkProgress();
    s.phase = QMetaEnum::fromType<SignalFinder::Phase>().valueToKey(int(finder->phase()));
    s.phase[0] = char(std::tolower(uchar(s.phase[0])));
    s.title = str(finder->title());
    s.text = str(finder->text());
    s.satellite = str(finder->satellite());
    s.transponder = str(finder->transponder());
    s.input = finder->input();
    s.level = finder->level();
    s.quality = finder->quality();
    s.best = finder->best();
    return s;
}

std::vector<std::string> finderTransponders(int orbital)
{
    std::vector<std::string> out;
    if (!core().tv)
        return out;
    for (const satip::TuneRequest &t : core().tv->finder()->transponders(orbital))
        out.push_back(str(SignalFinder::transponderName(t, orbital)));
    return out;
}

bool startFinder(int input, int orbital, int transponder)
{
    return core().tv && core().tv->finder()->start(input, orbital, transponder);
}

void stopFinder()
{
    if (core().tv)
        core().tv->finder()->stop();
}

void pauseFinder(bool paused)
{
    if (core().tv)
        core().tv->finder()->setPaused(paused);
}

void resetFinderBest()
{
    if (core().tv)
        core().tv->finder()->resetBest();
}

void checkSatellite()
{
    if (core().tv)
        core().tv->finder()->check();
}

std::vector<RecordingItem> recordings()
{
    std::vector<RecordingItem> list;
    if (!core().tv)
        return list;
    for (const QVariant &v : core().tv->recorder()->recordings()) {
        const QVariantMap m = v.toMap();
        RecordingItem r;
        r.id = str(m.value(QStringLiteral("id")).toString());
        r.channelName = str(m.value(QStringLiteral("channel")).toString());
        r.title = str(m.value(QStringLiteral("title")).toString());
        r.description = str(m.value(QStringLiteral("description")).toString());
        r.startMs = m.value(QStringLiteral("startMs")).toDouble();
        r.endMs = m.value(QStringLiteral("endMs")).toDouble();
        r.state = str(m.value(QStringLiteral("state")).toString());
        r.file = str(m.value(QStringLiteral("file")).toString());
        for (const QString &file : m.value(QStringLiteral("files")).toStringList())
            r.files.push_back(str(file));
        r.error = str(m.value(QStringLiteral("error")).toString());
        r.bytes = m.value(QStringLiteral("bytes")).toDouble();
        r.waiting = m.value(QStringLiteral("waiting")).toBool();
        list.push_back(std::move(r));
    }
    return list;
}

void requestApplications()
{
    if (core().tv)
        core().tv->requestApplications();
}

std::string applications()
{
    if (!core().tv || core().tv->applications().isEmpty())
        return {};
    const QJsonObject o = QJsonObject::fromVariantMap(core().tv->applications());
    return QJsonDocument(o).toJson(QJsonDocument::Compact).toStdString();
}

void toggleRecording()
{
    if (core().tv)
        core().tv->toggleRecording();
}

bool recordEvent(const GuideEvent &e)
{
    if (!core().tv)
        return false;
    const QVariantMap event{{QStringLiteral("title"), QString::fromStdString(e.title)},
                            {QStringLiteral("shortText"), QString::fromStdString(e.shortText)},
                            {QStringLiteral("startMs"), e.startMs},
                            {QStringLiteral("endMs"), e.endMs}};
    return core().tv->recordEvent(e.channelIndex, event);
}

bool isPlanned(int channelIndex, double startMs)
{
    return core().tv && core().tv->isPlanned(channelIndex, startMs);
}

void stopRecording(const std::string &id)
{
    if (core().tv)
        core().tv->recorder()->stop(QString::fromStdString(id));
}

void removeRecording(const std::string &id, bool deleteFile)
{
    if (core().tv)
        core().tv->recorder()->remove(QString::fromStdString(id), deleteFile);
}

bool recordingCopied(const std::string &id, const std::string &file)
{
    return core().tv && core().tv->recorder()->copied(QString::fromStdString(id), QString::fromStdString(file));
}

bool recordingMoved(const std::string &id, const std::string &file)
{
    return core().tv && core().tv->recorder()->moved(QString::fromStdString(id), QString::fromStdString(file));
}

bool renameRecording(const std::string &id, const std::string &name)
{
    return core().tv && core().tv->recorder()->rename(QString::fromStdString(id), QString::fromStdString(name));
}

void retryRecording(const std::string &id)
{
    if (core().tv)
        core().tv->recorder()->retry(QString::fromStdString(id));
}

RecordingPlan recordingPlan()
{
    RecordingPlan plan;
    if (!core().tv)
        return plan;
    const Recorder *recorder = core().tv->recorder();
    const QDateTime next = recorder->nextStart();
    if (next.isValid())
        plan.nextMs = double(next.toMSecsSinceEpoch());
    for (const Recording &r : recorder->list()) {
        if (r.state == Recording::State::Recording)
            plan.running.push_back(str(r.title));
    }
    return plan;
}

std::string recordingFolder()
{
    return core().tv ? str(core().tv->recorder()->folder()) : std::string();
}

void setRecordingFolder(const std::string &folder)
{
    if (core().tv)
        core().tv->recorder()->setFolder(QString::fromStdString(folder));
}

int recordingPadBefore()
{
    return core().tv ? core().tv->recorder()->padBeforeMinutes() : 0;
}

int recordingPadAfter()
{
    return core().tv ? core().tv->recorder()->padAfterMinutes() : 0;
}

void setRecordingPadding(int before, int after)
{
    if (!core().tv)
        return;
    core().tv->recorder()->setPadBeforeMinutes(before);
    core().tv->recorder()->setPadAfterMinutes(after);
}

void play(int channelIndex)
{
    if (core().tv)
        core().tv->play(channelIndex);
}

void stop()
{
    Core &c = core();
    c.videoRunning = false;
    c.paused = false;
    if (c.tv)
        c.tv->stop();
    c.changed(StatusChanged);
}

void setPaused(bool paused)
{
    core().paused = paused;
    core().changed(StatusChanged);
}

int Stream::read(char *data, int size, int timeoutMs) const
{
    auto *buffer = static_cast<satip::TsBuffer *>(m_buffer.get());
    if (!buffer)
        return 0;
    if (buffer->bytesAvailable() == 0 && !buffer->waitForData(timeoutMs))
        return 0;
    return int(buffer->read(data, size));
}

void Stream::wake() const
{
    if (m_buffer)
        static_cast<satip::TsBuffer *>(m_buffer.get())->wakeReaders();
}

TeletextSubtitles::TeletextSubtitles()
    : m_decoder(std::make_shared<satip::TeletextDecoder>())
{
}

void TeletextSubtitles::feed(const unsigned char *data, int size)
{
    static_cast<satip::TeletextDecoder *>(m_decoder.get())->feedPayload(reinterpret_cast<const char *>(data), size);
}

std::vector<TeletextSubtitles::Line> TeletextSubtitles::lines(int page) const
{
    std::vector<Line> lines;
    const auto p = static_cast<satip::TeletextDecoder *>(m_decoder.get())->page(page);
    if (!p)
        return lines;
    const auto cells = satip::renderTeletext(*p);
    for (int row = 1; row < 24; ++row) {
        if (!p->rowReceived[row])
            continue;
        QString text;
        int colour = -1;
        bool doubleHeight = false;
        for (const satip::TeletextCell &cell : cells[row]) {
            const QChar ch = cell.mosaic || cell.concealed ? QChar(u' ') : cell.ch;
            if (colour < 0 && !ch.isSpace())
                colour = cell.foreground;
            doubleHeight = doubleHeight || cell.doubleHeight;
            text += ch;
        }
        text = text.simplified();
        if (!text.isEmpty())
            lines.push_back({text.toStdString(), colour < 0 ? 7 : colour});
        // The row below is the lower half of this one.
        if (doubleHeight)
            ++row;
    }
    return lines;
}

void setStreamHandler(StreamHandler handler, void *context)
{
    core().streamHandler = handler;
    core().streamContext = context;
}

Stream currentStream()
{
    Stream s;
    if (core().tv)
        s.m_buffer = core().tv->streamBuffer();
    return s;
}

void playerLog(const std::string &message)
{
    qInfo("player: %s", message.c_str());
}

void videoStarted(const std::string &info)
{
    Core &c = core();
    if (!c.tv || c.videoRunning)
        return;
    c.videoRunning = true;
    qInfo("video %s", info.c_str());
    c.tv->videoStarted();
    c.changed(StatusChanged);
}

Status status()
{
    Status s;
    const Core &c = core();
    if (!c.tv)
        return s;
    const TvController *tv = c.tv;
    s.currentServer = tv->currentServer();
    s.currentChannel = tv->currentChannel();
    s.channelName = str(tv->channelName());
    s.channelNumber = tv->channelNumber();
    s.loadingChannels = tv->loadingChannels();
    s.message = str(tv->message());
    s.streaming = tv->streaming();
    s.dataMissing = tv->dataMissing();
    s.videoRunning = c.videoRunning;
    s.paused = c.paused;
    s.hasSignal = tv->hasSignal();
    s.locked = tv->locked();
    s.signalLevel = tv->signalLevel();
    s.signalQuality = tv->signalQuality();
    s.bitrate = tv->bitrate();
    s.nowTitle = str(tv->nowTitle());
    s.nowTime = str(tv->nowTime());
    s.nowProgress = tv->nowProgress();
    s.nextTitle = str(tv->nextTitle());
    s.nextTime = str(tv->nextTime());
    s.recordingCurrent = tv->recordingCurrent();
    s.hasApplications = tv->hasApplications();
    return s;
}

}
