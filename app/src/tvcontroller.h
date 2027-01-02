// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "channelmodel.h"
#include "channelstore.h"
#include "epgstore.h"
#include "epgupdater.h"
#include "logos.h"
#include "recorder.h"
#include "scancontroller.h"
#include "signalfinder.h"
#include "servermodel.h"
#include "streambroker.h"
#include "teletextmodel.h"

#include <satip/discovery.h>
#include <satip/stream.h>

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>

class Player;
class QNetworkAccessManager;

// Servers, their channels and the stream that is playing.
class TvController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(ServerModel *servers READ servers CONSTANT)
    Q_PROPERTY(StreamBroker *broker READ broker CONSTANT)
    Q_PROPERTY(Recorder *recorder READ recorder CONSTANT)
    Q_PROPERTY(TeletextModel *teletext READ teletext CONSTANT)
    // Whether the channel that plays is being recorded.
    Q_PROPERTY(bool recordingCurrent READ recordingCurrent NOTIFY recordingCurrentChanged)
    // A recording plays instead of live TV.
    Q_PROPERTY(QString playingFile READ playingFile NOTIFY playingFileChanged)
    Q_PROPERTY(ChannelModel *channels READ channels CONSTANT)
    Q_PROPERTY(ScanController *scan READ scan CONSTANT)
    Q_PROPERTY(EpgUpdater *guideUpdate READ guideUpdate CONSTANT)
    Q_PROPERTY(LogoProvider *logos READ logos CONSTANT)
    Q_PROPERTY(QString channelLogo READ channelLogo NOTIFY channelLogoChanged)
    // How RTSP channels are received; see Transport.
    Q_PROPERTY(int channelOrder READ channelOrder WRITE setChannelOrder NOTIFY channelOrderChanged)
    Q_PROPERTY(int transport READ transport WRITE setTransport NOTIFY transportChanged)
    // Manual server addresses, as entered.
    Q_PROPERTY(QStringList manualServers READ manualServers NOTIFY manualServersChanged)
    // A server was picked in an earlier run.
    Q_PROPERTY(bool hadServer READ hadServer CONSTANT)
    Q_PROPERTY(Player *player READ player WRITE setPlayer NOTIFY playerChanged)
    Q_PROPERTY(int currentServer READ currentServer NOTIFY currentServerChanged)
    Q_PROPERTY(int currentChannel READ currentChannel NOTIFY currentChannelChanged)
    Q_PROPERTY(QString channelName READ channelName NOTIFY currentChannelChanged)
    Q_PROPERTY(int channelNumber READ channelNumber NOTIFY currentChannelChanged)
    Q_PROPERTY(bool loadingChannels READ loadingChannels NOTIFY loadingChannelsChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool streaming READ streaming NOTIFY statsChanged)
    // Playing, but no data comes: the picture stands still.
    Q_PROPERTY(bool dataMissing READ dataMissing NOTIFY statsChanged)
    Q_PROPERTY(bool hasSignal READ hasSignal NOTIFY statsChanged)
    Q_PROPERTY(bool locked READ locked NOTIFY statsChanged)
    Q_PROPERTY(int signalLevel READ signalLevel NOTIFY statsChanged)
    Q_PROPERTY(int signalQuality READ signalQuality NOTIFY statsChanged)
    Q_PROPERTY(double bitrate READ bitrate NOTIFY statsChanged)
    Q_PROPERTY(QString statsText READ statsText NOTIFY statsChanged)
    // Now and next of the current channel.
    Q_PROPERTY(QString nowTitle READ nowTitle NOTIFY nowNextChanged)
    Q_PROPERTY(QString nowTime READ nowTime NOTIFY nowNextChanged)
    Q_PROPERTY(double nowProgress READ nowProgress NOTIFY nowNextChanged)
    Q_PROPERTY(QString nextTitle READ nextTitle NOTIFY nowNextChanged)
    Q_PROPERTY(QString nextTime READ nextTime NOTIFY nowNextChanged)

public:
    enum Transport { RtpUdp, RtpTcp, Http };
    Q_ENUM(Transport)

    explicit TvController(QObject *parent = nullptr);
    ~TvController() override;

    StreamBroker *broker() const { return m_broker; }
    Recorder *recorder() const { return m_recorder; }
    TeletextModel *teletext() const { return m_teletext; }
    bool recordingCurrent() const { return !m_currentKey.isEmpty() && m_recorder->isRecording(m_currentKey); }
    QString playingFile() const { return m_playingFile; }
    // Starts recording the channel that plays until its programme ends, or stops it.
    Q_INVOKABLE void toggleRecording();
    // Plans a recording of a guide event (a map from guideEvents()).
    Q_INVOKABLE bool recordEvent(int channelIndex, const QVariantMap &event);
    Q_INVOKABLE bool isPlanned(int channelIndex, double startMs) const;
    Q_INVOKABLE void playFile(const QString &path);
    // A short note in the status line.
    Q_INVOKABLE void showMessage(const QString &text) { setMessage(text); }
    ServerModel *servers() const { return m_servers; }
    ChannelModel *channels() const { return m_channels; }
    ScanController *scan() const { return m_scan; }
    SignalFinder *finder() const { return m_finder; }
    EpgUpdater *guideUpdate() const { return m_updater; }
    LogoProvider *logos() const { return m_logos; }
    QString channelLogo() const;
    // The logo URL of any channel, empty when there is none (yet).
    Q_INVOKABLE QString logoOf(int channelIndex) const;
    Player *player() const { return m_player; }
    void setPlayer(Player *player);
    // Whether the last channel plays again on start; on by default. Off on
    // iOS, where the picture only has a place once the player is open.
    void setResumeLastChannel(bool on) { m_resumeLastChannel = on; }

    // For the apps without a Player: streamReady() says a stream starts,
    // read from streamBuffer(), and videoStarted() reports the picture.
    std::shared_ptr<satip::TsBuffer> streamBuffer() const;
    void videoStarted();

    int currentServer() const { return m_currentServer; }
    int currentChannel() const { return m_channels->indexOfKey(m_currentKey); }
    QString channelName() const;
    int channelNumber() const;
    bool loadingChannels() const { return m_loadingChannels; }
    QString message() const { return m_message; }
    bool streaming() const;
    bool dataMissing() const { return m_dataMissing; }
    // Packets keep getting lost on the network, and HTTP may help.
    bool packetLoss() const;
    // Tries the channel over HTTP. The setting changes once it plays, or else
    // it goes back to the transport before.
    void useHttp();
    bool hasSignal() const { return m_signal.has_value(); }
    bool locked() const { return m_signal && m_signal->lock; }
    int signalLevel() const { return m_signal ? qRound(m_signal->levelPercent()) : 0; }
    int signalQuality() const { return m_signal ? qRound(m_signal->qualityPercent()) : 0; }
    double bitrate() const { return m_bitrate; }
    QString statsText() const;
    QString nowTitle() const { return m_nowNext.now.title; }
    // For Android, whose 24-hour setting QLocale doesn't know.
    void setClock24(bool on);
    QString clockText(const QDateTime &time) const;
    QString nowTime() const;
    double nowProgress() const;
    QString nextTitle() const { return m_nowNext.next.title; }
    QString nextTime() const;

    // The programme guide. Events are maps with title, texts, times and so on.
    Q_INVOKABLE bool hasGuide(int channelIndex) const;
    Q_INVOKABLE QString nameOf(int channelIndex) const;
    Q_INVOKABLE QVariantList guideEvents(int channelIndex) const;
    Q_INVOKABLE QVariantList searchGuide(const QString &text) const;
    // Events overlapping the range (milliseconds since the epoch), for the grid.
    Q_INVOKABLE QVariantList guideRange(int channelIndex, double fromMs, double toMs) const;
    // Visits every transponder of the list and collects its programme guide.
    // Stops playback, because it needs the tuner.
    Q_INVOKABLE void updateGuide();

    // For the stream info panel: tuning, server, transport, counters and a
    // list of PIDs with rates since the last call. Call about once a second.
    Q_INVOKABLE QVariantMap streamInfo();

    bool hadServer() const { return m_hadServer; }
    // The order after loading the server's list again.
    enum ChannelOrder { AskForOrder, MyOrder, ServerOrder };
    int channelOrder() const { return m_channelOrder; }
    void setChannelOrder(int order);
    int transport() const { return m_transport; }
    void setTransport(int transport);
    QStringList manualServers() const;
    Q_INVOKABLE void removeManualServer(const QString &address);
    // Name, model, UUID, addresses, tuners, BOOTID and so on, for the server page.
    Q_INVOKABLE QVariantMap serverDetails(int row) const;
    // When a server has no free tuner, try the others with the same reception.
    Q_PROPERTY(bool useOtherServers READ useOtherServers WRITE setUseOtherServers NOTIFY serverPinsChanged)
    bool useOtherServers() const;
    void setUseOtherServers(bool use);
    // Per server: a fixed frontend (0 any) and whether its channels stay on it.
    Q_INVOKABLE int serverFrontends(int row) const;
    Q_INVOKABLE QVariantMap serverPin(int row) const;
    Q_INVOKABLE void setServerPin(int row, int frontend, bool only);
    // Where the log file goes when it is switched on.
    Q_INVOKABLE static QString logFilePath();
    Q_INVOKABLE static void setDetailedLog(bool on);
    Q_INVOKABLE static void setLogFile(bool on);
    // A licence text from the licenses folder, by its file name without .txt.
    Q_INVOKABLE static QString licenseText(const QString &name);
    // Versions of qsatip and of the Qt it runs with.
    Q_INVOKABLE static QVariantMap versions();

    Q_INVOKABLE void selectServer(int row);
    Q_INVOKABLE void addServer(const QString &address);
    Q_INVOKABLE void reloadChannels();
    // Merges the server's M3U list into the channel list.
    Q_INVOKABLE void importServerList();
    // Whether to ask for the channel order before importServerList().
    Q_INVOKABLE bool askForOrder() const;
    // By file extension: .m3u/.m3u8 (the current view, for other players) or
    // .json (the whole list with favourites). Import replaces the list.
    Q_INVOKABLE bool exportChannels(const QUrl &file);
    Q_INVOKABLE bool importChannels(const QUrl &file);
    Q_INVOKABLE QString suggestedExportName(bool m3u) const;
    Q_INVOKABLE void play(int channelIndex);
    Q_INVOKABLE void zap(int delta);
    // By channel number; false when no channel has it.
    Q_INVOKABLE bool playNumber(int number);
    Q_INVOKABLE void playPrevious();
    Q_INVOKABLE void stop();

signals:
    // Live TV could not get a tuner; holders are what uses the server's tuners.
    void tunerConflict(const QStringList &holders);
    void recordingCurrentChanged();
    void playingFileChanged();
    void playerChanged();
    void streamReady();
    void currentServerChanged();
    void currentChannelChanged();
    void loadingChannelsChanged();
    void messageChanged();
    void statsChanged();
    void nowNextChanged();
    void channelLogoChanged();
    void channelOrderChanged();
    void transportChanged();
    void manualServersChanged();
    void serverPinsChanged();
    // The guide got new data; at most every few seconds.
    void guideChanged();

private:
    std::optional<satip::Stream::Options> optionsFor(const satip::M3uEntry &entry, int transport) const;
    // Other servers for the same transponder, in the order to try them.
    QList<satip::Stream::Options> fallbacksFor(const satip::Stream::Options &options, const satip::TuneRequest &tune) const;
    void applyPins();
    satip::M3uEntry entryFor(int channelIndex) const;
    void fetchServerList(bool merge, bool serverOrder = false, int attempt = 0);
    void saveStore();
    void startEpgCollection(const satip::TuneRequest &tune);
    void drainEpg();
    void updateTapPids();
    // Plays the current channel again after the connection was lost.
    void scheduleReconnect(const QString &why);
    void reconnect();
    void serverSeen(const satip::ServerInfo &server);
    void updateNowNext();
    QVariantMap eventMap(const EpgEvent &e) const;
    void dropStream();
    void watchStream(satip::Stream *stream);
    void loadIntoPlayer();
    // The wait for the first picture starts now.
    void expectPicture();
    void setMessage(const QString &message);
    // A message that goes away by itself after a few seconds.
    void setNote(const QString &note);
    void setDataMissing(bool missing);
    void checkEncrypted();
    void learnKinds();
    void learnFromTables(const QString &query, const satip::si::Pat &pat, const satip::si::Sdt &sdt);
    void checkNoPicture();
    void checkDamage();
    void checkPacketLoss();
    void checkHttpTrial();
    void leaveHttp(const QString &why);
    void updateStats();
    void restoreLastChannel();

    satip::Discovery *m_discovery;
    ServerModel *m_servers;
    ChannelStore m_store;
    ChannelModel *m_channels;
    ScanController *m_scan;
    SignalFinder *m_finder;
    QTimer m_saveTimer;
    EpgStore *m_epg;
    EpgUpdater *m_updater;
    LogoProvider *m_logos;
    int m_channelOrder = AskForOrder;
    int m_transport = RtpUdp;
    bool m_hadServer = false;
    QTimer m_guideChangedTimer;
    QTimer m_noteTimer;
    std::unique_ptr<satip::si::Decoder> m_epgDecoder;
    QTimer m_epgTimer;
    EpgStore::NowNext m_nowNext;
    // Learning the service of an M3U channel while it plays.
    QList<quint16> m_tunedPids;
    QString m_tunedQuery;
    std::optional<quint16> m_learnedPmtPid;
    QHash<quint16, quint64> m_pidPackets; // at the last streamInfo()
    QElapsedTimer m_pidTimer;
    std::optional<quint16> m_learnedSid;
    std::optional<QPair<quint16, quint16>> m_learnedStream; // onid, tsid
    QNetworkAccessManager *m_nam;
    QPointer<Player> m_player;
    bool m_resumeLastChannel = true;
    StreamBroker *m_broker;
    QPointer<StreamLease> m_lease; // live TV
    QPointer<satip::Stream> m_stream; // the session of m_lease
    Recorder *m_recorder;
    TeletextModel *m_teletext;
    QTimer m_reconnectTimer;
    QTimer m_stallTimer;
    int m_reconnectAttempts = 0;
    QElapsedTimer m_busySince; // the server has had no free tuner since
    QElapsedTimer m_lastSignal; // the last RTCP report of the live session
    bool m_dataMissing = false;
    bool m_videoShown = false; // the live session has shown a picture or played sound
    bool m_encrypted = false;  // its streams come scrambled
    QElapsedTimer m_streamStart;
    QString m_retriedKey; // the channel tuned again for want of a picture
    bool m_pmtScrambled = false; // the PMT of the channel names a CA system
    // The tables of the tuned transponder, to tell TV from radio in an M3U list.
    std::optional<satip::si::Pat> m_pat;
    std::optional<satip::si::Sdt> m_sdt;
    QHash<QString, quint32> m_bootIds; // per server UUID
    QString m_playingFile;
    int m_currentServer = -1;
    QString m_serverUuid;
    QString m_currentKey;
    QString m_previousKey;
    bool m_loadingChannels = false;
    bool m_pendingLoad = false;
    QString m_message;
    std::optional<satip::SignalStatus> m_signal;
    QTimer m_statsTimer;
    quint64 m_lastBytes = 0;
    double m_bitrate = 0;
    // What was missing or broken in the stream, as far as the log has it.
    struct Damage
    {
        quint64 lost = 0;   // RTP packets that never came
        quint64 gaps = 0;   // missing TS packets, for whatever reason
        quint64 broken = 0; // TS packets the tuner marked as damaged
    };
    Damage m_damage;
    bool m_damageSeen = false;
    QElapsedTimer m_damageLogged;
    quint64 m_lostBefore = 0;
    int m_lossScore = 0;
    bool m_packetLoss = false;
    QString m_httpTrial;    // the key of the channel that tries HTTP
    QString m_ownHost;      // the channel's server, without those that stand in
    QSet<QString> m_noHttp; // servers that don't play over HTTP
    std::optional<bool> m_clock24;
    QString m_restoreChannel;
};
