// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "tvcontroller.h"

#include "logfile.h"
#include "player.h"

#include <QCoreApplication>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QFileInfo>
#include <QFile>
#include <satip/version.h>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

using namespace satip;
using namespace Qt::StringLiterals;

Q_LOGGING_CATEGORY(lcTv, "qsatip.tv", QtInfoMsg)

TvController::TvController(QObject *parent)
    : QObject(parent),
      m_discovery(new Discovery(this)),
      m_servers(new ServerModel(m_discovery, this)),
      m_channels(new ChannelModel(&m_store, this)),
      m_scan(new ScanController(this)),
      m_finder(new SignalFinder([this] { return m_scan->tables(); }, this)),
      m_epg(new EpgStore(this)),
      m_updater(new EpgUpdater(m_epg, this)),
      m_logos(new LogoProvider(this)),
      m_nam(new QNetworkAccessManager(this)),
      m_broker(new StreamBroker(this, QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/sessions.json"_s)),
      m_recorder(nullptr),
      m_teletext(new TeletextModel(this))
{
    m_recorder = new Recorder(
        m_broker,
        [this](const QString &key) -> std::optional<RecordingSource> {
            const int index = m_channels->indexOfKey(key);
            if (index < 0)
                return std::nullopt;
            const M3uEntry entry = entryFor(index);
            const auto options = optionsFor(entry, m_transport);
            if (!options)
                return std::nullopt;
            const TuneRequest tune = entry.tune.value_or(TuneRequest{});
            return RecordingSource{*options, fallbacksFor(*options, tune), tune, m_store.channels[index].name};
        },
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/recordings.json"_s, this);
    connect(m_recorder, &Recorder::changed, this, &TvController::recordingCurrentChanged);
    connect(m_recorder, &Recorder::message, this, &TvController::setMessage);
    connect(this, &TvController::currentChannelChanged, this, &TvController::recordingCurrentChanged);
    m_epg->open();
    m_channels->setEpg(m_epg);
    connect(m_epg, &EpgStore::changed, this, &TvController::updateNowNext);
    m_channels->setLogos(m_logos);
    connect(m_logos, &LogoProvider::logosChanged, this, &TvController::channelLogoChanged);
    connect(this, &TvController::currentChannelChanged, this, &TvController::channelLogoChanged);
    connect(m_channels, &ChannelModel::changed, this, &TvController::channelLogoChanged);
    m_guideChangedTimer.setSingleShot(true);
    m_guideChangedTimer.setInterval(3000);
    m_noteTimer.setSingleShot(true);
    m_noteTimer.setInterval(4000);
    connect(&m_noteTimer, &QTimer::timeout, this, [this] { setMessage({}); });
    connect(&m_guideChangedTimer, &QTimer::timeout, this, &TvController::guideChanged);
    connect(m_epg, &EpgStore::changed, this, [this] {
        if (!m_guideChangedTimer.isActive())
            m_guideChangedTimer.start();
    });
    connect(m_updater, &EpgUpdater::tablesSeen, this, &TvController::learnFromTables);
    connect(m_updater, &EpgUpdater::finished, this, [this](int events) {
        setNote(tr("Programme guide updated: %n programme(s)", nullptr, events));
    });
    connect(this, &TvController::currentChannelChanged, this, &TvController::updateNowNext);
    m_epgTimer.setInterval(300); // teletext pages come in quickly
    connect(&m_epgTimer, &QTimer::timeout, this, &TvController::drainEpg);
    m_epgTimer.start();
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(500);
    connect(&m_saveTimer, &QTimer::timeout, this, &TvController::saveStore);
    connect(m_channels, &ChannelModel::changed, this, [this] {
        m_saveTimer.start();
        emit currentChannelChanged(); // the number may have moved
    });
    connect(m_channels, &ChannelModel::sorted, this, [this] {
        if (m_channelOrder == ServerOrder)
            setChannelOrder(MyOrder);
    });
    connect(m_scan, &ScanController::aboutToStart, this, &TvController::stop);
    connect(m_scan, &ScanController::aboutToStart, m_finder, &SignalFinder::stop);
    connect(m_finder, &SignalFinder::aboutToStart, this, [this] {
        stop();
        m_updater->cancel();
        m_scan->cancel();
    });
    connect(m_scan, &ScanController::errorOccurred, this, &TvController::setMessage);
    connect(m_scan, &ScanController::saveRequested, this, [this](const ChannelList &list) {
        m_store.mergeScan(list);
        m_store.sortByLcn();
        saveStore();
        m_channels->reset();
        emit currentChannelChanged();
        setNote(tr("%n channel(s) in the list", nullptr, int(m_store.channels.size())));
    });
    QSettings settings;
    m_transport = qBound(0, settings.value(QStringLiteral("stream/transport"), int(RtpUdp)).toInt(), 2);
    m_channelOrder = qBound(0, settings.value(QStringLiteral("channels/order"), int(AskForOrder)).toInt(), 2);
    m_serverUuid = settings.value(QStringLiteral("last/server")).toString();
    m_hadServer = !m_serverUuid.isEmpty();
    // Started hidden for recordings: nothing to watch.
    if (!qApp->property("startHidden").toBool())
        m_restoreChannel = settings.value(QStringLiteral("last/channel")).toString();
    QStringList manual = settings.value(QStringLiteral("servers/manual")).toStringList();
    manual += qApp->property("extraServers").toStringList();
    manual.removeDuplicates();
    for (const QString &address : std::as_const(manual))
        m_discovery->addManualServer(address);

    // Pick the last server again, or the first one found.
    connect(m_servers, &ServerModel::countChanged, this, &TvController::applyPins);
    connect(m_servers, &ServerModel::countChanged, this, [this] {
        const int row = m_servers->indexOf(m_serverUuid);
        if (row >= 0 && row != m_currentServer)
            selectServer(row);
        else if (m_currentServer < 0 && m_serverUuid.isEmpty() && m_servers->rowCount() > 0)
            selectServer(0);
        else if (row < 0 && m_currentServer >= 0) {
            m_currentServer = -1;
            emit currentServerChanged();
        }
    });
    connect(m_discovery, &Discovery::manualServerAdded, this, [](const QString &address, const ServerInfo &) {
        QSettings settings;
        QStringList list = settings.value(QStringLiteral("servers/manual")).toStringList();
        if (!list.contains(address)) {
            list.append(address);
            settings.setValue(QStringLiteral("servers/manual"), list);
        }
    });
    connect(m_discovery, &Discovery::manualServerAdded, this, &TvController::manualServersChanged);
    connect(m_discovery, &Discovery::serverAdded, this, &TvController::serverSeen);
    connect(m_discovery, &Discovery::serverChanged, this, &TvController::serverSeen);
    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &TvController::reconnect);
    // No data for this long while playing: the session is taken as lost.
    m_stallTimer.setSingleShot(true);
    m_stallTimer.setInterval(8000);
    connect(&m_stallTimer, &QTimer::timeout, this, [this] {
        // Reports still come: the server is there, the tuner has no signal.
        if (m_lastSignal.isValid() && m_lastSignal.elapsed() < m_stallTimer.interval()) {
            m_stallTimer.start();
            return;
        }
        scheduleReconnect(tr("no data from the server"));
    });
    connect(m_discovery, &Discovery::manualServerFailed, this, [this](const QString &address, const Error &e) {
        setMessage(tr("%1: %2").arg(address, e.message));
    });

    m_statsTimer.setInterval(1000);
    connect(&m_statsTimer, &QTimer::timeout, this, &TvController::updateStats);
    m_statsTimer.start();

    m_discovery->start();
}

TvController::~TvController()
{
    if (m_saveTimer.isActive())
        saveStore();
    m_player.clear();
}

void TvController::setPlayer(Player *player)
{
    if (player == m_player)
        return;
    m_player = player;
    if (m_player) {
        connect(m_player, &Player::playbackError, this,
                [this](const QString &message) { setMessage(tr("Playback failed: %1").arg(message)); });
        connect(m_player, &Player::videoRunningChanged, this, [this] {
            if (m_player->videoRunning())
                videoStarted();
        });
        connect(m_player, &Player::videoInfoChanged, this,
                [this] { qCInfo(lcTv) << "video" << m_player->videoInfo(); });
    }
    emit playerChanged();
}

void TvController::videoStarted()
{
    qCInfo(lcTv) << "video running";
    m_videoShown = true;
    m_retriedKey.clear();
    setMessage({});
    setDataMissing(false);
}

void TvController::setDataMissing(bool missing)
{
    if (missing == m_dataMissing)
        return;
    m_dataMissing = missing;
    emit statsChanged();
}

std::shared_ptr<satip::TsBuffer> TvController::streamBuffer() const
{
    return m_lease ? m_lease->bufferHandle() : nullptr;
}

QString TvController::channelName() const
{
    const Channel *c = m_channels->channel(currentChannel());
    return c ? c->name : QString();
}

int TvController::channelNumber() const
{
    return m_channels->number(currentChannel());
}

bool TvController::streaming() const
{
    return m_stream && m_stream->state() == Stream::State::Playing;
}

QString TvController::statsText() const
{
    if (!m_stream)
        return {};
    const StreamStatistics s = m_stream->statistics();
    QString text = tr("%1 Mbit/s").arg(m_bitrate, 0, 'f', 1);
    if (s.rtp.packets)
        text += tr(", lost %1").arg(s.rtp.lost);
    if (m_player && !m_player->videoInfo().isEmpty())
        text += QStringLiteral(", ") + m_player->videoInfo();
    return text;
}

void TvController::setTransport(int transport)
{
    transport = qBound(0, transport, 2);
    m_httpTrial.clear();
    if (transport == m_transport)
        return;
    m_transport = transport;
    QSettings().setValue(QStringLiteral("stream/transport"), transport);
    emit transportChanged();
}

QStringList TvController::manualServers() const
{
    return QSettings().value(QStringLiteral("servers/manual")).toStringList();
}

void TvController::removeManualServer(const QString &address)
{
    QSettings settings;
    QStringList list = settings.value(QStringLiteral("servers/manual")).toStringList();
    list.removeAll(address);
    settings.setValue(QStringLiteral("servers/manual"), list);
    // The server stays while discovery still sees it on the network.
    for (int row = 0; row < m_servers->rowCount(); ++row) {
        const ServerInfo *server = m_servers->server(row);
        if (server && server->manual && (address.contains(server->host()) || server->location.toString() == address)) {
            m_discovery->removeManualServer(server->uuid);
            break;
        }
    }
    emit manualServersChanged();
}

QVariantMap TvController::serverDetails(int row) const
{
    const ServerInfo *s = m_servers->server(row);
    if (!s)
        return {};
    const ServerDescription &d = s->description;
    QStringList tuners;
    for (const Capability &c : d.capabilities)
        tuners << tr("%n tuner(s) %1", nullptr, c.frontends).arg(toQueryValue(c.system).toUpper());
    QStringList locations;
    for (const QUrl &u : s->locations)
        locations << u.toString();
    auto text = [](const QString &v) { return v.isEmpty() ? QStringLiteral("–") : v; };
    return {{QStringLiteral("name"), s->displayName()},
            {QStringLiteral("manufacturer"), text(d.manufacturer)},
            {QStringLiteral("model"), text(QStringList{d.modelName, d.modelNumber}.join(u' ').trimmed())},
            {QStringLiteral("description"), text(d.modelDescription)},
            {QStringLiteral("serial"), text(d.serialNumber)},
            {QStringLiteral("uuid"), s->uuid},
            {QStringLiteral("server"), text(s->serverHeader)},
            {QStringLiteral("locations"), locations.join(u'\n')},
            {QStringLiteral("tuners"), tuners.isEmpty() ? tr("none announced") : tuners.join(QStringLiteral(", "))},
            {QStringLiteral("bootId"), s->bootId ? QString::number(*s->bootId) : QStringLiteral("–")},
            {QStringLiteral("configId"), s->configId ? QString::number(*s->configId) : QStringLiteral("–")},
            {QStringLiteral("deviceId"), s->deviceId ? QString::number(*s->deviceId) : QStringLiteral("–")},
            {QStringLiteral("manual"), s->manual},
            {QStringLiteral("lastSeen"), QLocale().toString(s->lastSeen.toLocalTime(), QLocale::ShortFormat)},
            {QStringLiteral("web"), d.presentationUrl.isValid() ? s->location.resolved(d.presentationUrl).toString() : QString()}};
}

void TvController::setDetailedLog(bool on)
{
    QLoggingCategory::setFilterRules(on ? QStringLiteral("satip.*.debug=true\nqsatip.*.debug=true") : QString());
}

QString TvController::logFilePath()
{
    return ::logFilePath();
}

void TvController::setLogFile(bool on)
{
    writeLogFile(on);
}

QString TvController::licenseText(const QString &name)
{
    QFile file(QStringLiteral(":/licenses/") + name + QStringLiteral(".txt"));
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

QVariantMap TvController::versions()
{
    return {{QStringLiteral("app"), satip::version()}, {QStringLiteral("qt"), QString::fromLatin1(qVersion())}};
}

void TvController::selectServer(int row)
{
    const ServerInfo *server = m_servers->server(row);
    if (!server)
        return;
    const bool sameServer = server->uuid == m_serverUuid && m_currentServer >= 0;
    m_currentServer = row;
    emit currentServerChanged();
    if (sameServer)
        return;
    if (m_serverUuid != server->uuid) {
        m_restoreChannel.clear();
        m_serverUuid = server->uuid;
        QSettings().setValue(QStringLiteral("last/server"), m_serverUuid);
    }
    stop();
    reloadChannels();
}

void TvController::addServer(const QString &address)
{
    if (!address.trimmed().isEmpty())
        m_discovery->addManualServer(address.trimmed());
}

void TvController::reloadChannels()
{
    const ServerInfo *server = m_servers->server(m_currentServer);
    m_logos->setServer(server ? server->uuid : QString());
    if (m_saveTimer.isActive())
        saveStore();
    m_store = ChannelStore{};
    m_channels->reset();
    m_currentKey.clear();
    m_previousKey.clear();
    emit currentChannelChanged();
    if (!server) {
        m_scan->setServer({}, 554, {});
        m_finder->setServer({}, 554);
        return;
    }
    QStringList systems;
    for (const Capability &c : server->description.capabilities) {
        const QString name = isSatellite(c.system) ? QStringLiteral("dvbs")
                           : isCable(c.system)     ? QStringLiteral("dvbc")
                                                   : QStringLiteral("dvbt");
        if (!systems.contains(name))
            systems << name;
    }
    m_scan->setServer(server->host(), 554, systems);
    m_finder->setServer(server->host(), 554);

    // The saved list, or the server's own to begin with.
    QString error;
    if (auto stored = ChannelStore::load(ChannelStore::pathFor(server->uuid), &error); stored && !stored->isEmpty()) {
        m_store = *stored;
        m_channels->reset();
        restoreLastChannel();
        return;
    }
    fetchServerList(false);
}

void TvController::setChannelOrder(int order)
{
    order = qBound(0, order, 2);
    if (order == m_channelOrder)
        return;
    m_channelOrder = order;
    QSettings().setValue(QStringLiteral("channels/order"), order);
    emit channelOrderChanged();
}

void TvController::importServerList()
{
    fetchServerList(true, m_channelOrder == ServerOrder);
}

bool TvController::askForOrder() const
{
    // After a scan the keys don't match those of an M3U list.
    return m_channelOrder == AskForOrder && m_store.source == ChannelStore::Source::M3u && !m_store.isEmpty();
}

void TvController::fetchServerList(bool merge, bool serverOrder, int attempt)
{
    const ServerInfo *server = m_servers->server(m_currentServer);
    if (!server)
        return;
    const QUrl url = server->description.m3uUrl;
    if (!url.isValid()) {
        setMessage(m_store.isEmpty() ? tr("%1 offers no channel list. Search for channels to fill it.").arg(server->displayName())
                                     : tr("%1 offers no channel list").arg(server->displayName()));
        return;
    }
    m_loadingChannels = true;
    emit loadingChannelsChanged();
    QNetworkRequest request(url);
    request.setTransferTimeout(10000);
    QNetworkReply *reply = m_nam->get(request);
    const QString uuid = server->uuid;
    const QUrl serverUrl = server->location;
    connect(reply, &QNetworkReply::finished, this, [this, reply, uuid, serverUrl, merge, serverOrder, attempt] {
        reply->deleteLater();
        if (uuid != m_serverUuid)
            return;
        // The first request can fail while iOS or macOS still asks for
        // local network access.
        const auto error = reply->error();
        if (error != QNetworkReply::NoError && error < QNetworkReply::ContentAccessDenied && attempt < 2) {
            QTimer::singleShot(2000, this, [this, uuid, merge, serverOrder, attempt] {
                if (uuid == m_serverUuid)
                    fetchServerList(merge, serverOrder, attempt + 1);
            });
            return;
        }
        m_loadingChannels = false;
        emit loadingChannelsChanged();
        if (error != QNetworkReply::NoError) {
            setMessage(tr("Could not load the channel list: %1").arg(reply->errorString()));
            return;
        }
        const QList<M3uEntry> entries = parseM3u(reply->readAll(), serverUrl);
        if (entries.isEmpty()) {
            setMessage(tr("The server's channel list is empty"));
            return;
        }
        if (!merge)
            m_store = ChannelStore{};
        m_store.mergeM3u(entries, serverOrder ? ChannelStore::Order::List : ChannelStore::Order::Keep);
        saveStore();
        m_channels->reset();
        emit currentChannelChanged();
        if (!merge)
            restoreLastChannel();
    });
}

namespace {

// How long to try for a tuner: servers drop a session that went silent after a minute.
constexpr int BusyRetryMs = 75000;

bool isM3uFile(const QString &path)
{
    return path.endsWith(u".m3u", Qt::CaseInsensitive) || path.endsWith(u".m3u8", Qt::CaseInsensitive);
}

}

QString TvController::suggestedExportName(bool m3u) const
{
    const ServerInfo *server = m_servers->server(m_currentServer);
    QString name = server ? server->displayName() : QStringLiteral("channels");
    name.replace(QRegularExpression(QStringLiteral("[^\\w.-]+")), QStringLiteral("-"));
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QUrl::fromLocalFile(dir + u'/' + name + (m3u ? u".m3u"_s : u".json"_s)).toString();
}

bool TvController::exportChannels(const QUrl &file)
{
    const QString path = file.toLocalFile();
    const ServerInfo *server = m_servers->server(m_currentServer);
    if (path.isEmpty() || !server)
        return false;
    const QByteArray data = isM3uFile(path) ? m_store.toM3u(m_channels->exportChannels(), server->host()) : m_store.toJson();
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) < 0 || !out.commit()) {
        setMessage(tr("Could not write %1: %2").arg(path, out.errorString()));
        return false;
    }
    setNote(tr("Saved %1").arg(QFileInfo(path).fileName()));
    return true;
}

bool TvController::importChannels(const QUrl &file)
{
    const QString path = file.toLocalFile();
    const ServerInfo *server = m_servers->server(m_currentServer);
    if (path.isEmpty() || !server)
        return false;
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        setMessage(tr("Could not read %1: %2").arg(path, in.errorString()));
        return false;
    }
    const QByteArray data = in.readAll();
    if (isM3uFile(path) || data.trimmed().startsWith("#EXTM3U")) {
        const QList<M3uEntry> entries = parseM3u(data, server->location);
        if (entries.isEmpty()) {
            setMessage(tr("%1 has no channels").arg(QFileInfo(path).fileName()));
            return false;
        }
        m_store.mergeM3u(entries);
    } else {
        QString error;
        auto store = ChannelStore::fromJson(data, &error);
        if (!store) {
            setMessage(tr("%1 is no channel list: %2").arg(QFileInfo(path).fileName(), error));
            return false;
        }
        m_store = *store;
    }
    saveStore();
    m_channels->reset();
    emit currentChannelChanged();
    setNote(tr("%n channel(s) in the list", nullptr, int(m_store.channels.size())));
    return true;
}

void TvController::saveStore()
{
    m_saveTimer.stop();
    if (m_serverUuid.isEmpty())
        return;
    QString error;
    if (!m_store.save(ChannelStore::pathFor(m_serverUuid), &error))
        setMessage(tr("Could not save the channel list: %1").arg(error));
}

void TvController::restoreLastChannel()
{
    if (!m_resumeLastChannel)
        return;
    // Saved as the key; older versions saved the name.
    int index = m_channels->indexOfKey(m_restoreChannel);
    for (int i = 0; index < 0 && i < m_store.channels.size(); ++i) {
        if (m_store.channels[i].name == m_restoreChannel)
            index = i;
    }
    if (index >= 0)
        play(index);
}

M3uEntry TvController::entryFor(int channelIndex) const
{
    const ServerInfo *server = m_servers->server(m_currentServer);
    return m_store.entry(channelIndex, server ? server->host() : QString());
}

std::optional<Stream::Options> TvController::optionsFor(const M3uEntry &entry, int transport) const
{
    Stream::Options o;
    o.host = entry.url.host();
    switch (entry.type) {
    case M3uEntry::Type::Rtsp:
        o.transport = Stream::Transport::RtpUnicast;
        o.rtspPort = quint16(entry.url.port(554));
        if (entry.streamId && !entry.tune) {
            o.joinStreamId = entry.streamId;
            return o;
        }
        if (transport == RtpTcp) {
            o.transport = Stream::Transport::RtpTcp;
        } else if (transport == Http) {
            // The HTTP port is not announced; servers that move it (SatPI)
            // serve the description on the same port.
            o.transport = Stream::Transport::Http;
            o.httpPort = 80;
            for (int row = 0; row < m_servers->rowCount(); ++row) {
                const ServerInfo *server = m_servers->server(row);
                if (server && server->host() == o.host)
                    o.httpPort = quint16(server->location.port(80));
            }
        }
        return o;
    case M3uEntry::Type::Http:
        o.transport = Stream::Transport::Http;
        o.httpPort = quint16(entry.url.port(80));
        return o;
    case M3uEntry::Type::Rtp:
        o.transport = Stream::Transport::MulticastReceive;
        o.multicastGroup = QHostAddress(entry.url.host());
        o.multicastPort = quint16(entry.url.port(0));
        if (const ServerInfo *server = m_servers->server(m_currentServer))
            o.host = server->host();
        return o;
    case M3uEntry::Type::Other:
        break;
    }
    return std::nullopt;
}

void TvController::play(int channelIndex)
{
    const Channel *channel = m_channels->channel(channelIndex);
    if (!channel)
        return;
    if (m_scan->running()) {
        setNote(tr("A channel search is running"));
        return;
    }
    m_finder->stop();
    m_updater->cancel();
    m_reconnectTimer.stop();
    m_busySince.invalidate();
    const M3uEntry entryValue = entryFor(channelIndex);
    const M3uEntry *entry = &entryValue;
    if (channel->key != m_httpTrial)
        m_httpTrial.clear();
    const bool trial = !m_httpTrial.isEmpty();
    const auto options = optionsFor(*entry, trial ? int(Http) : m_transport);
    if (!options) {
        setMessage(tr("Cannot play %1").arg(entry->rawUrl));
        return;
    }
    // A second click on the channel that is starting or playing changes nothing.
    if (channel->key == m_currentKey && m_stream
        && (m_stream->state() == Stream::State::Opening || m_stream->state() == Stream::State::Playing))
        return;
    if (channel->key != m_currentKey)
        m_previousKey = m_currentKey;
    m_currentKey = channel->key;
    emit currentChannelChanged();
    qCInfo(lcTv) << "play" << entry->name << entry->url.toString();
    m_restoreChannel = channel->key;
    if (!m_playingFile.isEmpty()) {
        m_playingFile.clear();
        emit playingFileChanged();
    }
    QSettings().setValue(QStringLiteral("last/channel"), channel->key);
    m_signal.reset();
    // The time without a picture on the last channel doesn't count for this one.
    m_streamStart.start();
    setMessage(tr("Tuning…"));
    m_pendingLoad = true;
    TuneRequest tune = entry->tune.value_or(TuneRequest{});
    // SDT and EIT for the programme guide, TOT for the country of the logos.
    if (tune.pids && tune.pids->mode == PidList::Mode::List) {
        for (quint16 pid : {si::Pid::Sdt, si::Pid::Eit, si::Pid::Tdt}) {
            if (!tune.pids->pids.contains(pid))
                tune.pids->pids << pid;
        }
    }
    startEpgCollection(tune);

    m_ownHost = options->host;
    // Another server's HTTP says nothing about this one's.
    const QList<Stream::Options> fallbacks = trial ? QList<Stream::Options>{} : fallbacksFor(*options, tune);
    StreamLease *lease = m_broker->acquire(QList<Stream::Options>{*options} + fallbacks, tune, tr("Live TV"), m_lease);
    m_lease = lease;
    updateTapPids();
    connect(lease, &StreamLease::ready, this, [this, lease] {
        if (lease != m_lease)
            return;
        // Another server may have taken over.
        watchStream(lease->stream());
        m_reconnectAttempts = 0;
        m_reconnectTimer.stop();
        m_busySince.invalidate();
        if (m_pendingLoad)
            loadIntoPlayer();
    });
    QStringList hosts{options->host};
    for (const Stream::Options &o : fallbacks)
        hosts << o.host;
    connect(lease, &StreamLease::failed, this, [this, lease, hosts](const Error &e) {
        if (lease != m_lease)
            return;
        const bool busy = e.kind == Error::Kind::ServiceUnavailable || e.kind == Error::Kind::NotEnoughBandwidth;
        if (!m_httpTrial.isEmpty() && !busy) {
            m_noHttp.insert(m_ownHost);
            leaveHttp(e.message);
            return;
        }
        // It played and the connection went: try again rather than give up.
        const bool lost = e.kind == Error::Kind::Network || e.kind == Error::Kind::Timeout;
        if (lease->isReady() || (lost && m_reconnectAttempts > 0)) {
            scheduleReconnect(e.message);
            return;
        }
        const QStringList others = m_broker->holders(hosts, lease);
        // A server with one tuner refuses a second transponder while a recording runs.
        if (busy && !others.isEmpty()) {
            m_httpTrial.clear();
            setMessage(tr("The tuner is in use: %1").arg(others.join(u", ")));
        } else if (busy) {
            // Someone else has it, or the server hasn't noticed yet that they left.
            if (!m_busySince.isValid())
                m_busySince.start();
            if (m_busySince.elapsed() < BusyRetryMs) {
                qCInfo(lcTv) << "no free tuner, trying again";
                setMessage(tr("No free tuner. Trying again…"));
                m_reconnectTimer.start(3000);
                return;
            }
            if (!m_httpTrial.isEmpty()) {
                leaveHttp(e.message);
                return;
            }
            setMessage(tr("No free tuner"));
        } else
            setMessage(e.message);
        emit tunerConflict(others);
    });
    watchStream(lease->stream());
}

namespace {

// Whether a tuner of this system can take the request: DVB-S2 tuners do
// DVB-S, T2 tuners DVB-T, C2 tuners DVB-C.
bool canTune(DeliverySystem tuner, DeliverySystem wanted)
{
    if (tuner == wanted)
        return true;
    return (tuner == DeliverySystem::DvbS2 && wanted == DeliverySystem::DvbS)
        || (tuner == DeliverySystem::DvbT2 && wanted == DeliverySystem::DvbT)
        || (tuner == DeliverySystem::DvbC2 && wanted == DeliverySystem::DvbC);
}

QString pinKey(const QString &uuid, const char *what)
{
    return u"servers/"_s + uuid + u'/' + QLatin1String(what);
}

}

bool TvController::useOtherServers() const
{
    return QSettings().value(u"servers/useOthers"_s, true).toBool();
}

void TvController::setUseOtherServers(bool use)
{
    QSettings().setValue(u"servers/useOthers"_s, use);
    emit serverPinsChanged();
}

int TvController::serverFrontends(int row) const
{
    const ServerInfo *server = m_servers->server(row);
    if (!server)
        return 0;
    int n = 0;
    for (const Capability &c : server->description.capabilities)
        n += c.frontends;
    return n;
}

QVariantMap TvController::serverPin(int row) const
{
    const ServerInfo *server = m_servers->server(row);
    if (!server)
        return {};
    QSettings settings;
    return {{u"frontend"_s, settings.value(pinKey(server->uuid, "frontend"), 0).toInt()},
            {u"only"_s, settings.value(pinKey(server->uuid, "only"), false).toBool()}};
}

void TvController::setServerPin(int row, int frontend, bool only)
{
    const ServerInfo *server = m_servers->server(row);
    if (!server)
        return;
    QSettings settings;
    settings.setValue(pinKey(server->uuid, "frontend"), frontend);
    settings.setValue(pinKey(server->uuid, "only"), only);
    applyPins();
    emit serverPinsChanged();
}

void TvController::applyPins()
{
    QSettings settings;
    for (int row = 0; row < m_servers->rowCount(); ++row) {
        const ServerInfo *server = m_servers->server(row);
        if (!server)
            continue;
        const int fe = settings.value(pinKey(server->uuid, "frontend"), 0).toInt();
        m_broker->setPinnedFrontend(server->host(), fe > 0 ? std::optional<int>(fe) : std::nullopt);
    }
}

QList<Stream::Options> TvController::fallbacksFor(const Stream::Options &options, const TuneRequest &tune) const
{
    QList<Stream::Options> list;
    if (!useOtherServers() || !tune.msys || options.joinStreamId || options.transport == Stream::Transport::MulticastReceive)
        return list;
    QSettings settings;
    for (int row = 0; row < m_servers->rowCount(); ++row) {
        const ServerInfo *server = m_servers->server(row);
        if (server && server->host() == options.host && settings.value(pinKey(server->uuid, "only"), false).toBool())
            return {};
    }
    for (int row = 0; row < m_servers->rowCount(); ++row) {
        const ServerInfo *server = m_servers->server(row);
        if (!server || server->host() == options.host)
            continue;
        const auto &caps = server->description.capabilities;
        if (!std::any_of(caps.cbegin(), caps.cend(), [&tune](const Capability &c) { return canTune(c.system, *tune.msys); }))
            continue;
        Stream::Options o = options;
        o.host = server->host();
        o.rtspPort = server->rtspPort();
        o.httpPort = quint16(server->location.port(80));
        list << o;
    }
    return list;
}

void TvController::toggleRecording()
{
    const int index = currentChannel();
    if (index < 0)
        return;
    const Channel &c = m_store.channels[index];
    const QString id = m_recorder->recordingId(c.key);
    if (!id.isEmpty()) {
        m_recorder->stop(id);
        setNote(tr("Recording stopped"));
        return;
    }
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const EpgEvent &e = m_nowNext.now;
    const bool known = e.isValid() && e.start <= now && now < e.end();
    const QDateTime end = known ? e.end() : now.addSecs(2 * 3600);
    // From now; the padding after the programme still applies.
    const QString planned = m_recorder->schedule(c.key, c.name, known ? e.title : QString(),
                                                 known ? e.shortText : QString(), now, end);
    if (planned.isEmpty())
        setNote(tr("This channel is already being recorded"));
    else
        setNote(known ? tr("Recording “%1”").arg(e.title) : tr("Recording for two hours"));
}

bool TvController::recordEvent(int channelIndex, const QVariantMap &event)
{
    const Channel *c = m_channels->channel(channelIndex);
    if (!c)
        return false;
    const QDateTime start = QDateTime::fromMSecsSinceEpoch(qint64(event.value(u"startMs"_s).toDouble()), QTimeZone::UTC);
    const QDateTime end = QDateTime::fromMSecsSinceEpoch(qint64(event.value(u"endMs"_s).toDouble()), QTimeZone::UTC);
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (end <= now)
        return false;
    const QString id = m_recorder->schedule(c->key, c->name, event.value(u"title"_s).toString(),
                                            event.value(u"shortText"_s).toString(), qMax(start, now), end);
    if (id.isEmpty()) {
        setNote(tr("Already planned"));
        return false;
    }
    setNote(start <= now ? tr("Recording “%1”").arg(event.value(u"title"_s).toString())
                            : tr("Planned: %1").arg(event.value(u"title"_s).toString()));
    return true;
}

bool TvController::isPlanned(int channelIndex, double startMs) const
{
    const Channel *c = m_channels->channel(channelIndex);
    if (!c)
        return false;
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(qint64(startMs), QTimeZone::UTC).addSecs(60);
    for (const Recording &r : m_recorder->list()) {
        if (r.channelKey == c->key && (r.state == Recording::State::Scheduled || r.state == Recording::State::Recording)
            && r.start <= t && t < r.end)
            return true;
    }
    return false;
}

void TvController::playFile(const QString &path)
{
    if (!m_player)
        return;
    stop();
    m_currentKey.clear();
    emit currentChannelChanged();
    m_playingFile = path;
    emit playingFileChanged();
    m_player->playFile(path);
    setMessage({});
}

void TvController::expectPicture()
{
    m_videoShown = false;
    m_encrypted = false;
    m_streamStart.start();
}

void TvController::watchStream(Stream *stream)
{
    if (stream == m_stream)
        return;
    if (m_stream)
        m_stream->disconnect(this);
    m_stallTimer.stop();
    m_lastSignal.invalidate();
    setDataMissing(false);
    expectPicture();
    m_stream = stream;
    m_lastBytes = 0;
    m_lostBefore = 0;
    m_lossScore = 0;
    m_packetLoss = false;
    if (!stream)
        return;
    connect(stream, &Stream::stateChanged, this, [this](Stream::State) { emit statsChanged(); });
    connect(stream, &Stream::errorOccurred, this, [this](const Error &e) {
        // A refused retune leaves the old channel playing.
        if (m_stream->state() == Stream::State::Playing && m_lease && m_lease->isReady())
            setMessage(e.message);
    });
    connect(stream, &Stream::signalStatusChanged, this, [this](const SignalStatus &s) {
        m_lastSignal.start();
        const bool wasLocked = m_signal && m_signal->lock;
        m_signal = s;
        emit statsChanged();
        if ((m_player && m_player->videoRunning()) || m_encrypted)
            return;
        if (!s.lock && s.level > 0)
            setMessage(tr("No signal (level %1 %)").arg(qRound(s.levelPercent())));
        else if (!s.lock)
            setMessage(tr("No signal"));
        else if (!wasLocked)
            setMessage(tr("Tuning…"));
    });
    connect(stream, &Stream::aliveChanged, this, [this](bool alive) {
        if (alive) {
            m_stallTimer.stop();
            if (m_dataMissing && m_message == tr("No data from the server"))
                setMessage({});
            setDataMissing(false);
        } else if (m_stream->state() == Stream::State::Playing) {
            setMessage(tr("No data from the server"));
            setDataMissing(true);
            m_stallTimer.start();
        }
    });
}

void TvController::startEpgCollection(const TuneRequest &tune)
{
    m_tunedPids = tune.pids ? tune.pids->pids : QList<quint16>{};
    m_tunedQuery = tune.toQuery();
    m_learnedPmtPid.reset();
    m_pidPackets.clear();
    m_pidTimer.invalidate();
    if (m_lease)
        m_lease->buffer()->resetStatistics();
    m_learnedSid.reset();
    m_learnedStream.reset();
    m_pmtScrambled = false;
    m_pat.reset();
    m_sdt.reset();
    if (m_lease)
        m_lease->buffer()->takeTapped(); // the old transponder's

    // Teletext: from the scan, else from the PMT once the PAT names it.
    const Channel *current = m_channels->channel(currentChannel());
    quint16 teletextPid = 0;
    if (current && current->service && !current->service->teletext.isEmpty())
        teletextPid = current->service->teletext.first().pid;
    m_teletext->setPid(teletextPid);

    si::Decoder::Callbacks cb;
    cb.eit = [this](const si::Eit &eit) { m_epg->add(eit); };
    cb.pmt = [this](const si::Pmt &pmt) {
        if (!m_learnedSid || pmt.programNumber != *m_learnedSid)
            return;
        m_pmtScrambled = pmt.scrambled;
        if (m_teletext->pid())
            return;
        for (const si::ElementaryStream &es : pmt.streams) {
            if (es.kind == si::ElementaryStream::Kind::Teletext && (m_tunedPids.isEmpty() || m_tunedPids.contains(es.pid))) {
                m_teletext->setPid(es.pid);
                updateTapPids();
                break;
            }
        }
    };
    // For a channel without a known service: its PMT PID is in the request,
    // the PAT names the service of that PMT, the SDT the network and stream.
    auto learn = [this] {
        const int index = currentChannel();
        if (index < 0 || !m_learnedSid || !m_learnedStream || !m_store.channels[index].serviceRef.isEmpty())
            return;
        m_store.channels[index].serviceRef = EpgStore::serviceRef(m_learnedStream->first, m_learnedStream->second, *m_learnedSid);
        qCInfo(lcTv) << "service of" << m_store.channels[index].name << "is" << m_store.channels[index].serviceRef;
        m_saveTimer.start();
        updateNowNext();
    };
    cb.pat = [this, learn](const si::Pat &pat) {
        if (!m_pat) {
            m_pat = pat;
            learnKinds();
        }
        for (const si::Pat::Program &p : pat.programs) {
            if (m_tunedPids.contains(p.pmtPid)) {
                const bool known = m_learnedPmtPid == p.pmtPid;
                m_learnedSid = p.programNumber;
                m_learnedPmtPid = p.pmtPid;
                if (!known)
                    updateTapPids();
                break;
            }
        }
        learn();
    };
    cb.sdt = [this, learn](const si::Sdt &sdt) {
        if (sdt.actual)
            m_learnedStream = qMakePair(sdt.originalNetworkId, sdt.transportStreamId);
        if (sdt.actual && !m_sdt) {
            m_sdt = sdt;
            learnKinds();
        }
        learn();
    };
    // Only one country is clear: on satellite the table often names several.
    cb.time = [this, tune](const si::TimeInfo &time) {
        QSet<QString> countries;
        for (const si::TimeOffset &o : time.offsets)
            countries.insert(o.country.toUpper());
        if (time.fromTot && countries.size() == 1)
            m_logos->setBroadcastCountry(m_serverUuid, tune, *countries.cbegin());
    };
    si::Decoder::Options o;
    o.pmt = true;
    o.nit = false;
    o.eitSchedule = true;
    o.eitOther = true;
    m_epgDecoder = std::make_unique<si::Decoder>(cb, o);
}

void TvController::updateTapPids()
{
    if (!m_lease)
        return;
    QList<quint16> pids{si::Pid::Pat, si::Pid::Sdt, si::Pid::Eit, si::Pid::Tdt};
    if (m_teletext->pid())
        pids << m_teletext->pid();
    // The PMT also tells whether the channel is encrypted.
    if (m_learnedPmtPid)
        pids << *m_learnedPmtPid;
    m_lease->buffer()->setTapPids(pids);
}

void TvController::drainEpg()
{
    if (!m_lease || !m_epgDecoder)
        return;
    const QByteArray data = m_lease->buffer()->takeTapped();
    if (!data.isEmpty()) {
        m_epgDecoder->feed(data);
        m_teletext->feed(data);
    }
}

void TvController::updateNowNext()
{
    const Channel *c = m_channels->channel(currentChannel());
    m_nowNext = c ? m_epg->nowNext(c->serviceRef) : EpgStore::NowNext{};
    emit nowNextChanged();
}

void TvController::setClock24(bool on)
{
    if (m_clock24 == on)
        return;
    m_clock24 = on;
    emit nowNextChanged();
    emit guideChanged();
}

QString TvController::clockText(const QDateTime &time) const
{
    const QLocale l;
    QString format = l.timeFormat(QLocale::ShortFormat);
    // The language's own format, unless the device asks for the other clock.
    if (m_clock24 && *m_clock24 == format.contains(u'a', Qt::CaseInsensitive))
        format = *m_clock24 ? QStringLiteral("HH:mm") : QStringLiteral("h:mm AP");
    return l.toString(time.toLocalTime().time(), format);
}

QString TvController::nowTime() const
{
    if (!m_nowNext.now.isValid())
        return {};
    return QStringLiteral("%1–%2").arg(clockText(m_nowNext.now.start), clockText(m_nowNext.now.end()));
}

double TvController::nowProgress() const
{
    if (!m_nowNext.now.isValid() || m_nowNext.now.duration <= 0)
        return -1;
    return qBound(0.0, double(m_nowNext.now.start.secsTo(QDateTime::currentDateTimeUtc())) / m_nowNext.now.duration, 1.0);
}

QString TvController::nextTime() const
{
    if (!m_nowNext.next.isValid())
        return {};
    return clockText(m_nowNext.next.start);
}

QString TvController::channelLogo() const
{
    return logoOf(currentChannel());
}

QString TvController::logoOf(int channelIndex) const
{
    const Channel *c = m_channels->channel(channelIndex);
    return c ? m_logos->logoFor(*c) : QString();
}

QString TvController::nameOf(int channelIndex) const
{
    const Channel *c = m_channels->channel(channelIndex);
    return c ? c->name : QString();
}

bool TvController::hasGuide(int channelIndex) const
{
    const Channel *c = m_channels->channel(channelIndex);
    return c && !c->serviceRef.isEmpty();
}

QVariantMap TvController::eventMap(const EpgEvent &e) const
{
    const QLocale l;
    const QDateTime start = e.start.toLocalTime();
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const bool running = e.start <= now && now < e.end();
    const QDate today = QDate::currentDate();
    QString day = l.toString(start.date(), QStringLiteral("dddd, d MMMM"));
    if (start.date() == today)
        day = tr("Today");
    else if (start.date() == today.addDays(1))
        day = tr("Tomorrow");
    return {{QStringLiteral("title"), e.title},
            {QStringLiteral("shortText"), e.shortText},
            {QStringLiteral("longText"), e.longText},
            {QStringLiteral("day"), day},
            {QStringLiteral("startTime"), clockText(e.start)},
            {QStringLiteral("timeText"), QStringLiteral("%1–%2").arg(clockText(e.start), clockText(e.end()))},
            {QStringLiteral("minutes"), e.duration / 60},
            {QStringLiteral("genre"), EpgStore::genreName(e.genre)},
            {QStringLiteral("age"), e.minimumAge},
            {QStringLiteral("running"), running},
            {QStringLiteral("progress"), running ? double(e.start.secsTo(now)) / qMax(1, e.duration) : -1.0},
            {QStringLiteral("startMs"), e.start.toMSecsSinceEpoch()},
            {QStringLiteral("endMs"), e.end().toMSecsSinceEpoch()}};
}

QVariantList TvController::guideEvents(int channelIndex) const
{
    QVariantList list;
    const Channel *c = m_channels->channel(channelIndex);
    if (!c || c->serviceRef.isEmpty())
        return list;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (const EpgEvent &e : m_epg->events(c->serviceRef, now, now.addDays(14)))
        list << eventMap(e);
    return list;
}

QVariantList TvController::guideRange(int channelIndex, double fromMs, double toMs) const
{
    QVariantList list;
    const Channel *c = m_channels->channel(channelIndex);
    if (!c || c->serviceRef.isEmpty())
        return list;
    const QDateTime from = QDateTime::fromMSecsSinceEpoch(qint64(fromMs), QTimeZone::UTC);
    const QDateTime to = QDateTime::fromMSecsSinceEpoch(qint64(toMs), QTimeZone::UTC);
    for (const EpgEvent &e : m_epg->events(c->serviceRef, from, to))
        list << eventMap(e);
    return list;
}

void TvController::updateGuide()
{
    if (m_updater->running() || m_scan->running() || m_finder->running())
        return;
    if (m_recorder->activeCount() > 0) {
        setNote(tr("The guide is updated when no recording runs"));
        return;
    }
    // One visit per transponder: the first channel of each.
    QList<EpgUpdater::Target> targets;
    QSet<QString> seen;
    for (int i = 0; i < m_store.channels.size(); ++i) {
        const M3uEntry entry = entryFor(i);
        const auto options = optionsFor(entry, m_transport);
        if (!entry.tune || !options || options->joinStreamId || options->transport == Stream::Transport::MulticastReceive)
            continue;
        TuneRequest tune = *entry.tune;
        tune.pids.reset();
        const QString key = options->host + u'|' + tune.toQuery();
        if (seen.contains(key))
            continue;
        seen.insert(key);
        targets << EpgUpdater::Target{*options, tune, tr("%1 MHz").arg(tune.freq.value_or(0))};
    }
    if (targets.isEmpty()) {
        setNote(tr("No channels to collect a programme guide from"));
        return;
    }
    stop();
    m_updater->start(targets);
}

namespace {

QString streamLabel(const QString &kind, const ScanStream &s)
{
    QStringList parts{kind};
    if (!s.language.isEmpty())
        parts << s.language;
    if (!s.codec.isEmpty())
        parts << u'(' + s.codec + u')';
    if (s.audioDescription)
        parts << TvController::tr("description");
    return parts.join(u' ');
}

}

QVariantMap TvController::streamInfo()
{
    QVariantMap info;
    if (!m_stream)
        return info;
    const StreamStatistics st = m_stream->statistics();
    const ServerInfo *server = m_servers->server(m_currentServer);
    info[u"server"_s] = server ? server->displayName() + u" ("_s + m_stream->options().host + u')' : m_stream->options().host;
    info[u"transport"_s] = m_stream->transportDescription();
    info[u"session"_s] = QString::fromLatin1(m_stream->sessionId());
    info[u"streamId"_s] = m_stream->streamId() ? QString::number(*m_stream->streamId()) : QString();
    info[u"query"_s] = m_tunedQuery;
    if (m_signal) {
        info[u"frontend"_s] = m_signal->fe;
        info[u"tuned"_s] = m_signal->tuning.toQuery();
    }
    info[u"rtpPackets"_s] = double(st.rtp.packets);
    info[u"lost"_s] = double(st.rtp.lost);
    info[u"reordered"_s] = double(st.rtp.reordered);
    info[u"duplicates"_s] = double(st.rtp.duplicates);
    info[u"late"_s] = double(st.rtp.late);
    info[u"resyncs"_s] = double(st.rtp.resyncs);
    info[u"dropped"_s] = double(st.bytesDropped);
    info[u"receiveBuffer"_s] = st.receiveBufferSize;
    info[u"transportErrors"_s] = double((m_lease ? m_lease->buffer()->transportErrors() : 0));
    info[u"bitrate"_s] = m_bitrate;
    if (m_player)
        info[u"video"_s] = m_player->videoInfo();

    // Names for the PIDs: from the scan, or what the tables told us.
    QHash<quint16, QString> names{{0x0000, tr("PAT")},  {0x0001, tr("CAT")},   {0x0010, tr("NIT")},
                                  {0x0011, tr("SDT")},  {0x0012, tr("EIT")},   {0x0014, tr("TDT/TOT")},
                                  {0x1fff, tr("Padding")}};
    const Channel *c = m_channels->channel(currentChannel());
    if (c && c->service) {
        const ScanService &s = *c->service;
        names.insert(s.pmtPid, tr("PMT"));
        if (s.videoPid)
            names.insert(s.videoPid, tr("Video") + (s.videoCodec.isEmpty() ? QString() : u" ("_s + s.videoCodec + u')'));
        for (const ScanStream &a : s.audio)
            names.insert(a.pid, streamLabel(tr("Audio"), a));
        for (const ScanStream &t : s.subtitles)
            names.insert(t.pid, streamLabel(tr("Subtitles"), t));
        for (const ScanStream &t : s.teletext)
            names.insert(t.pid, streamLabel(tr("Teletext"), t));
        if (s.pcrPid != 0x1fff && !names.contains(s.pcrPid))
            names.insert(s.pcrPid, tr("PCR"));
    } else if (m_learnedPmtPid) {
        names.insert(*m_learnedPmtPid, tr("PMT"));
    }

    const double seconds = m_pidTimer.isValid() ? std::max(0.2, m_pidTimer.restart() / 1000.0) : 0;
    if (!m_pidTimer.isValid())
        m_pidTimer.start();
    QVariantList pids;
    for (const TsPidStatistics &p : m_lease ? m_lease->buffer()->pidStatistics() : QList<TsPidStatistics>{}) {
        const quint64 before = m_pidPackets.value(p.pid, p.packets);
        m_pidPackets.insert(p.pid, p.packets);
        const double kbps = seconds > 0 ? double(p.packets - before) * 188 * 8 / 1000 / seconds : 0;
        pids << QVariantMap{{u"pid"_s, p.pid},
                            {u"name"_s, names.value(p.pid)},
                            {u"kbps"_s, kbps},
                            {u"packets"_s, double(p.packets)},
                            {u"ccErrors"_s, double(p.continuityErrors)},
                            {u"scrambled"_s, p.scrambled}};
    }
    info[u"pids"_s] = pids;
    return info;
}

QVariantList TvController::searchGuide(const QString &text) const
{
    QVariantList list;
    for (const EpgEvent &e : m_epg->search(text)) {
        const int index = m_channels->indexOfServiceRef(e.service);
        if (index < 0)
            continue; // a service not in this server's list
        QVariantMap m = eventMap(e);
        m.insert(QStringLiteral("channelIndex"), index);
        m.insert(QStringLiteral("channelName"), m_store.channels[index].name);
        list << m;
    }
    return list;
}

void TvController::loadIntoPlayer()
{
    m_pendingLoad = false;
    if (!m_lease)
        return;
    // A player does not follow a PID change inside one stream: it starts over.
    m_lease->buffer()->clear();
    // The stream can be the last channel's, tuned to this one.
    expectPicture();
    emit streamReady();
    if (m_player)
        m_player->playBuffer(m_lease->bufferHandle());
}

void TvController::zap(int delta)
{
    const int next = m_channels->neighbour(currentChannel(), delta);
    if (next >= 0)
        play(next);
}

bool TvController::playNumber(int number)
{
    for (int i = 0; i < m_channels->totalCount(); ++i) {
        if (m_channels->number(i) == number) {
            play(i);
            return true;
        }
    }
    return false;
}

void TvController::playPrevious()
{
    const int index = m_channels->indexOfKey(m_previousKey);
    if (index >= 0)
        play(index);
}

void TvController::dropStream()
{
    watchStream(nullptr);
    if (m_lease)
        m_broker->release(m_lease);
    m_lease.clear();
}

void TvController::scheduleReconnect(const QString &why)
{
    if (m_currentKey.isEmpty() || m_reconnectTimer.isActive())
        return;
    if (!m_httpTrial.isEmpty()) {
        m_noHttp.insert(m_ownHost);
        leaveHttp(why);
        return;
    }
    static const int delays[] = {2, 5, 10, 20, 30};
    const int delay = delays[qMin(m_reconnectAttempts, 4)];
    qCInfo(lcTv) << "connection lost:" << why << "- again in" << delay << "s";
    setMessage(tr("Connection lost (%1). Trying again…").arg(why));
    m_stallTimer.stop();
    m_reconnectTimer.start(delay * 1000);
}

void TvController::reconnect()
{
    m_reconnectTimer.stop();
    const int index = currentChannel();
    if (index < 0)
        return;
    ++m_reconnectAttempts;
    // A fresh session: the old one may be gone with the server.
    dropStream();
    if (m_player)
        m_player->stop();
    // play() skips the channel that plays; this one has to start over.
    const QString previous = m_previousKey;
    m_currentKey.clear();
    const QElapsedTimer busySince = m_busySince;
    play(index);
    m_busySince = busySince;
    if (m_busySince.isValid())
        setMessage(tr("No free tuner. Trying again…"));
    m_previousKey = previous;
}

void TvController::serverSeen(const ServerInfo &server)
{
    const bool restarted = server.bootId && m_bootIds.contains(server.uuid) && m_bootIds.value(server.uuid) != *server.bootId;
    if (server.bootId)
        m_bootIds.insert(server.uuid, *server.bootId);
    const bool ours = m_stream && m_stream->options().host == server.host();
    if (restarted)
        qCInfo(lcTv) << server.displayName() << "restarted";
    // Back after an outage, or restarted under a running session: go now.
    if ((m_reconnectTimer.isActive() && (ours || server.uuid == m_serverUuid)) || (restarted && ours))
        reconnect();
}

void TvController::stop()
{
    m_reconnectTimer.stop();
    m_stallTimer.stop();
    m_httpTrial.clear();
    m_reconnectAttempts = 0;
    setDataMissing(false);
    if (m_player)
        m_player->stop();
    dropStream();
    m_pendingLoad = false;
    m_signal.reset();
    m_bitrate = 0;
    m_lastBytes = 0;
    emit statsChanged();
}

void TvController::setNote(const QString &note)
{
    setMessage(note);
    m_noteTimer.start();
}

void TvController::setMessage(const QString &message)
{
    m_noteTimer.stop();
    if (message == m_message)
        return;
    if (!message.isEmpty())
        qCInfo(lcTv) << "message:" << message;
    m_message = message;
    emit messageChanged();
}

void TvController::updateStats()
{
    if (!m_stream) {
        m_bitrate = 0;
        return;
    }
    const quint64 bytes = m_stream->statistics().bytes;
    m_bitrate = bytes >= m_lastBytes ? double(bytes - m_lastBytes) * 8 / 1e6 : 0;
    m_lastBytes = bytes;
    checkEncrypted();
    checkHttpTrial();
    checkNoPicture();
    checkDamage();
    checkPacketLoss();
    emit statsChanged();
}

// For the detailed log: what gets lost while a channel plays, at most every
// 10 s. Gaps without a loss on the network come from the server or its signal.
void TvController::checkDamage()
{
    if (!m_lease || !streaming())
        return;
    const RtpCounters rtp = m_stream->statistics().rtp;
    // After a long gap the lost packets aren't counted, only the resync.
    Damage now{rtp.lost + rtp.resyncs, 0, m_lease->buffer()->transportErrors()};
    const auto pids = m_lease->buffer()->pidStatistics();
    for (const TsPidStatistics &p : pids)
        now.gaps += p.continuityErrors;
    // A channel change has gaps of its own.
    if (m_streamStart.elapsed() < 3000 || now.lost < m_damage.lost || now.gaps < m_damage.gaps
        || now.broken < m_damage.broken) {
        m_damage = now;
        m_damageSeen = false;
        return;
    }
    if (now.lost == m_damage.lost && now.gaps == m_damage.gaps && now.broken == m_damage.broken)
        return;
    if (m_damageLogged.isValid() && m_damageLogged.elapsed() < 10000)
        return;
    // A loss is counted before the gap it leaves, so wait for the next round.
    if (!m_damageSeen) {
        m_damageSeen = true;
        return;
    }
    m_damageSeen = false;
    qCDebug(lcTv).noquote() << u"damaged: %1 packets lost on the network, %2 gaps, %3 broken from the tuner, "
                              "signal %4 %, quality %5 %, %6"_s
                                  .arg(now.lost - m_damage.lost).arg(now.gaps - m_damage.gaps)
                                  .arg(now.broken - m_damage.broken).arg(signalLevel()).arg(signalQuality())
                                  .arg(m_stream->transportDescription());
    m_damage = now;
    m_damageLogged.start();
}

// A few losses can happen on any network. This is about those that come in
// several seconds close to each other.
void TvController::checkPacketLoss()
{
    if (!streaming())
        return;
    const RtpCounters rtp = m_stream->statistics().rtp;
    const quint64 lost = rtp.lost + rtp.resyncs;
    const bool more = lost > m_lostBefore;
    m_lostBefore = lost;
    // A channel change has gaps of its own.
    if (m_streamStart.elapsed() < 3000)
        return;
    // Half a minute without losses, and it is over.
    m_lossScore = more ? qMin(30, m_lossScore + 3) : qMax(0, m_lossScore - 1);
    if (m_lossScore >= 9)
        m_packetLoss = true;
    else if (m_lossScore == 0)
        m_packetLoss = false;
}

bool TvController::packetLoss() const
{
    if (!m_packetLoss || !m_stream)
        return false;
    const Stream::Options &o = m_stream->options();
    // A joined stream can't change, and a recording may hold the only tuner.
    // While another server stands in, its HTTP says nothing about this one's.
    return (o.transport == Stream::Transport::RtpUnicast || o.transport == Stream::Transport::RtpTcp)
        && !o.joinStreamId && o.host == m_ownHost && !m_noHttp.contains(o.host)
        && m_broker->holders(o.host, m_lease).isEmpty();
}

void TvController::useHttp()
{
    if (!m_stream || m_currentKey.isEmpty() || m_stream->options().transport == Stream::Transport::Http)
        return;
    m_httpTrial = m_currentKey;
    reconnect();
    // Not a lost connection.
    m_reconnectAttempts = 0;
}

// Some servers answer with a web page or nothing at all, so HTTP is only
// kept once the channel plays.
void TvController::checkHttpTrial()
{
    if (m_httpTrial.isEmpty() || !streaming() || m_stream->options().transport != Stream::Transport::Http
        || m_reconnectTimer.isActive())
        return;
    if ((m_videoShown || m_encrypted) && m_stream->statistics().bytes > 0) {
        setTransport(Http);
    } else if (m_streamStart.elapsed() >= 12000) {
        m_noHttp.insert(m_ownHost);
        leaveHttp(QStringLiteral("no picture"));
    }
}

// Back to the transport in the settings.
void TvController::leaveHttp(const QString &why)
{
    qCInfo(lcTv) << "no HTTP:" << why;
    m_httpTrial.clear();
    m_busySince.invalidate();
    m_reconnectTimer.start(0);
}

// After a retune a server sometimes delivers next to nothing, though it
// keeps the session alive; tuning the channel again helps. Once per channel.
void TvController::checkNoPicture()
{
    if (m_videoShown || m_encrypted || !m_lease || !streaming() || m_streamStart.elapsed() < 12000
        || m_currentKey.isEmpty() || m_retriedKey == m_currentKey || m_reconnectTimer.isActive())
        return;
    m_retriedKey = m_currentKey;
    qCInfo(lcTv) << "no picture or sound after 12 s: tuning again";
    reconnect();
}

void TvController::learnKinds()
{
    if (m_pat && m_sdt && !m_tunedQuery.isEmpty())
        learnFromTables(m_tunedQuery, *m_pat, *m_sdt);
}

// An M3U list says neither what is radio nor which service a line is. The
// PAT of a transponder names the program of each PMT PID, the SDT its type
// and the network: that fills in every M3U channel on this transponder, so
// the guide has programmes for channels that never played.
void TvController::learnFromTables(const QString &query, const si::Pat &pat, const si::Sdt &sdt)
{
    if (!sdt.actual)
        return;
    auto transponder = [](QStringView query) {
        auto t = TuneRequest::fromQuery(query);
        if (!t)
            return QString();
        t->pids.reset();
        return t->toQuery();
    };
    const QString tuned = transponder(query);
    if (tuned.isEmpty())
        return;
    QHash<quint16, quint16> programOfPmt;
    for (const si::Pat::Program &p : pat.programs)
        programOfPmt.insert(p.pmtPid, p.programNumber);
    QHash<quint16, Channel::Kind> kindOf;
    for (const si::Service &s : sdt.services) {
        if (s.isRadio())
            kindOf.insert(s.serviceId, Channel::Kind::Radio);
        else if (s.isTv())
            kindOf.insert(s.serviceId, Channel::Kind::Tv);
    }
    QList<int> changed;
    int refs = 0;
    for (int i = 0; i < m_store.channels.size(); ++i) {
        Channel &c = m_store.channels[i];
        if (c.service)
            continue;
        const qsizetype q = c.url.indexOf(u'?');
        if (q < 0)
            continue;
        const auto tune = TuneRequest::fromQuery(QStringView(c.url).mid(q + 1));
        if (!tune || !tune->pids || transponder(tune->toQuery()) != tuned)
            continue;
        for (quint16 pid : tune->pids->pids) {
            const auto program = programOfPmt.constFind(pid);
            if (program == programOfPmt.constEnd())
                continue;
            bool change = false;
            const QString ref = EpgStore::serviceRef(sdt.originalNetworkId, sdt.transportStreamId, *program);
            if (c.serviceRef.isEmpty()) {
                c.serviceRef = ref;
                change = true;
                ++refs;
            }
            const auto kind = kindOf.constFind(*program);
            if (c.kind != Channel::Kind::Other && kind != kindOf.constEnd() && *kind != c.kind) {
                c.kind = *kind;
                change = true;
            }
            if (change)
                changed << i;
            break;
        }
    }
    if (changed.isEmpty())
        return;
    qCInfo(lcTv) << "learned about" << changed.size() << "channels," << refs << "of them for the guide";
    m_saveTimer.start();
    if (m_channels->view() == ChannelModel::AllView) {
        for (int i : std::as_const(changed))
            m_channels->channelChanged(i);
    } else {
        m_channels->reset(); // rows come and go
    }
    if (refs > 0) {
        updateNowNext();
        if (!m_guideChangedTimer.isActive())
            m_guideChangedTimer.start();
    }
}

// Nothing shows yet, and the channel is encrypted: its packets arrive
// scrambled, or the channel list or its PMT says so (some servers leave out
// what they can't decrypt). Say so in place of "No signal". A CI module
// takes a few seconds to start decrypting, so wait.
void TvController::checkEncrypted()
{
    if (m_videoShown || m_encrypted || !m_lease || !streaming() || m_streamStart.elapsed() < 6000)
        return;
    const Channel *c = m_channels->channel(currentChannel());
    bool scrambled = m_pmtScrambled || (c && c->scrambled);
    for (const TsPidStatistics &p : m_lease->buffer()->pidStatistics()) {
        // Below 0x20 are the tables, which are never scrambled.
        if (p.pid >= 0x20 && p.pid != 0x1fff && p.scrambled && p.packets > 50)
            scrambled = true;
    }
    if (!scrambled)
        return;
    m_encrypted = true;
    qCInfo(lcTv) << "no picture from an encrypted channel";
    setMessage(tr("This channel is encrypted, and the server doesn't decrypt it."));
}
