// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "QSatipBridge.h"

#include "channelmodel.h"
#include "epgupdater.h"
#include "mpvplayer.h" // for TvController's QPointer
#include "servermodel.h"
#include "tvcontroller.h"

#include <QCoreApplication>
#include <QPointer>
#include <QTimer>
#include <QtPlugin>

#include <satip/teletext.h>
#include <satip/tsbuffer.h>

#include <utility>

Q_IMPORT_PLUGIN(QSQLiteDriverPlugin)
Q_IMPORT_PLUGIN(QSecureTransportBackend)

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

void start(ChangeHandler handler, void *context)
{
    Core &c = core();
    if (c.app)
        return;
    c.handler = handler;
    c.context = context;

    // Qt's timers and sockets then run in the app's own run loop, so Qt
    // needs no exec() and no thread of its own.
    qputenv("QT_EVENT_DISPATCHER_CORE_FOUNDATION", "1");
    static int argc = 1;
    static char name[] = "qsatip";
    static char *argv[] = {name, nullptr};
    c.app = new QCoreApplication(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("qsatip"));
    QCoreApplication::setOrganizationName(QStringLiteral("qsatip"));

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
    auto guide = [] { core().changed(GuideChanged); };
    QObject::connect(tv, &TvController::guideChanged, guide);
    EpgUpdater *up = tv->guideUpdate();
    QObject::connect(up, &EpgUpdater::runningChanged, guide);
    QObject::connect(up, &EpgUpdater::progressChanged, guide);
    c.changed(ServersChanged | ChannelsChanged | StatusChanged | GuideChanged);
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

void importServerList()
{
    if (core().tv)
        core().tv->importServerList();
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

std::vector<Channel> channels()
{
    std::vector<Channel> list;
    const Core &c = core();
    if (!c.tv)
        return list;
    ChannelModel *m = c.tv->channels();
    list.reserve(m->rowCount());
    for (int row = 0; row < m->rowCount(); ++row) {
        const QModelIndex i = m->index(row);
        if (i.data(ChannelModel::HiddenRole).toBool())
            continue;
        Channel ch;
        ch.index = i.data(ChannelModel::ChannelIndexRole).toInt();
        ch.number = i.data(ChannelModel::NumberRole).toInt();
        ch.name = str(i.data(ChannelModel::NameRole).toString());
        ch.initials = str(i.data(ChannelModel::InitialsRole).toString());
        ch.radio = i.data(ChannelModel::RadioRole).toBool();
        ch.hd = i.data(ChannelModel::HdRole).toBool();
        ch.scrambled = i.data(ChannelModel::ScrambledRole).toBool();
        ch.favourite = i.data(ChannelModel::FavouriteRole).toBool();
        ch.playable = i.data(ChannelModel::PlayableRole).toBool();
        ch.hasGuide = c.tv->hasGuide(ch.index);
        ch.nowTitle = str(i.data(ChannelModel::NowTitleRole).toString());
        ch.nowProgress = i.data(ChannelModel::NowProgressRole).toDouble();
        ch.nextTitle = str(i.data(ChannelModel::NextTitleRole).toString());
        ch.logo = str(i.data(ChannelModel::LogoRole).toString());
        list.push_back(std::move(ch));
    }
    return list;
}

void setChannelFilter(const std::string &text)
{
    if (core().tv)
        core().tv->channels()->setFilter(QString::fromStdString(text));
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
    return s;
}

}
