// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "channelmodel.h"
#include "servermodel.h"

#include <satip/discovery.h>
#include <satip/stream.h>

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class MpvItem;
class QNetworkAccessManager;

// Servers, their channels and the stream that is playing.
class TvController : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Tv)
    QML_SINGLETON
    Q_PROPERTY(ServerModel *servers READ servers CONSTANT)
    Q_PROPERTY(ChannelModel *channels READ channels CONSTANT)
    Q_PROPERTY(MpvItem *player READ player WRITE setPlayer NOTIFY playerChanged)
    Q_PROPERTY(int currentServer READ currentServer NOTIFY currentServerChanged)
    Q_PROPERTY(int currentChannel READ currentChannel NOTIFY currentChannelChanged)
    Q_PROPERTY(QString channelName READ channelName NOTIFY currentChannelChanged)
    Q_PROPERTY(int channelNumber READ channelNumber NOTIFY currentChannelChanged)
    Q_PROPERTY(bool loadingChannels READ loadingChannels NOTIFY loadingChannelsChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool streaming READ streaming NOTIFY statsChanged)
    Q_PROPERTY(bool hasSignal READ hasSignal NOTIFY statsChanged)
    Q_PROPERTY(bool locked READ locked NOTIFY statsChanged)
    Q_PROPERTY(int signalLevel READ signalLevel NOTIFY statsChanged)
    Q_PROPERTY(int signalQuality READ signalQuality NOTIFY statsChanged)
    Q_PROPERTY(double bitrate READ bitrate NOTIFY statsChanged)
    Q_PROPERTY(QString statsText READ statsText NOTIFY statsChanged)

public:
    explicit TvController(QObject *parent = nullptr);
    ~TvController() override;

    ServerModel *servers() const { return m_servers; }
    ChannelModel *channels() const { return m_channels; }
    MpvItem *player() const { return m_player; }
    void setPlayer(MpvItem *player);

    int currentServer() const { return m_currentServer; }
    int currentChannel() const { return m_currentChannel; }
    QString channelName() const;
    int channelNumber() const;
    bool loadingChannels() const { return m_loadingChannels; }
    QString message() const { return m_message; }
    bool streaming() const;
    bool hasSignal() const { return m_signal.has_value(); }
    bool locked() const { return m_signal && m_signal->lock; }
    int signalLevel() const { return m_signal ? qRound(m_signal->levelPercent()) : 0; }
    int signalQuality() const { return m_signal ? qRound(m_signal->qualityPercent()) : 0; }
    double bitrate() const { return m_bitrate; }
    QString statsText() const;

    Q_INVOKABLE void selectServer(int row);
    Q_INVOKABLE void addServer(const QString &address);
    Q_INVOKABLE void reloadChannels();
    Q_INVOKABLE void play(int channelIndex);
    Q_INVOKABLE void zap(int delta);
    // By channel number; false when no channel has it.
    Q_INVOKABLE bool playNumber(int number);
    Q_INVOKABLE void playPrevious();
    Q_INVOKABLE void stop();

signals:
    void playerChanged();
    void currentServerChanged();
    void currentChannelChanged();
    void loadingChannelsChanged();
    void messageChanged();
    void statsChanged();

private:
    std::optional<satip::Stream::Options> optionsFor(const satip::M3uEntry &entry) const;
    void dropStream();
    void loadIntoPlayer();
    void setMessage(const QString &message);
    void updateStats();
    void restoreLastChannel();

    satip::Discovery *m_discovery;
    ServerModel *m_servers;
    ChannelModel *m_channels;
    QNetworkAccessManager *m_nam;
    QPointer<MpvItem> m_player;
    QPointer<satip::Stream> m_stream;
    int m_currentServer = -1;
    QString m_serverUuid;
    int m_currentChannel = -1;
    int m_previousChannel = -1;
    bool m_loadingChannels = false;
    bool m_pendingLoad = false;
    QString m_message;
    std::optional<satip::SignalStatus> m_signal;
    QTimer m_statsTimer;
    quint64 m_lastBytes = 0;
    double m_bitrate = 0;
    QString m_restoreChannel;
};
