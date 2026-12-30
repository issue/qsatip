// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "player.h"
#include "session.h"

#include <QImage>
#include <QMutex>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

// The desktop's player, on the player the Android app has too: playback,
// tracks, picture settings and the timeshift ring. VideoView draws it.
class TvPlayer : public Player, public player::Host
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool videoRunning READ videoRunning NOTIFY videoRunningChanged)
    Q_PROPERTY(QString videoInfo READ videoInfo NOTIFY videoInfoChanged)
    // Lists of {id, label, selected}.
    Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList subtitleTracks READ subtitleTracks NOTIFY tracksChanged)
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY volumeChanged)
    // No sound for now, whatever muted says.
    Q_PROPERTY(bool silent READ silent WRITE setSilent NOTIFY volumeChanged)
    // "auto", "16:9", "4:3", "21:9" or "stretch" (fill the item, ignoring the aspect).
    Q_PROPERTY(QString aspect READ aspect WRITE setAspect NOTIFY pictureChanged)
    // Fill the item and crop what sticks out, for 4:3 or letterboxed pictures.
    Q_PROPERTY(bool fill READ fill WRITE setFill NOTIFY pictureChanged)
    // Zoom in steps of 10 %, 0 for none.
    Q_PROPERTY(int zoom READ zoom WRITE setZoom NOTIFY pictureChanged)
    // "auto", "yes" or "no".
    Q_PROPERTY(QString deinterlace READ deinterlace WRITE setDeinterlace NOTIFY pictureChanged)
    Q_PROPERTY(bool hardwareDecoding READ hardwareDecoding WRITE setHardwareDecoding NOTIFY pictureChanged)
    // ISO 639-2 codes; empty audio means the system language.
    Q_PROPERTY(QString audioLanguage READ audioLanguage WRITE setAudioLanguage NOTIFY languagesChanged)
    Q_PROPERTY(QString subtitleLanguage READ subtitleLanguage WRITE setSubtitleLanguage NOTIFY languagesChanged)
    // A name from audioDevices(), "auto" for the system default.
    Q_PROPERTY(QString audioDevice READ audioDevice WRITE setAudioDevice NOTIFY audioDeviceChanged)
    // Timeshift: how many minutes of live TV are kept on disk; 0 keeps a
    // short buffer in memory only. Applies from the next channel.
    Q_PROPERTY(int timeshiftMinutes READ timeshiftMinutes WRITE setTimeshiftMinutes NOTIFY timeshiftChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY playStateChanged)
    // Seconds; the buffered range is what can be sought.
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double bufferStart READ bufferStart NOTIFY positionChanged)
    Q_PROPERTY(double bufferEnd READ bufferEnd NOTIFY positionChanged)
    Q_PROPERTY(bool live READ live NOTIFY positionChanged)
    // Seconds of a file; 0 for live TV.
    Q_PROPERTY(double duration READ duration NOTIFY positionChanged)
    // How far playback is behind the newest buffered picture.
    Q_PROPERTY(double behindLive READ behindLive NOTIFY positionChanged)

public:
    explicit TvPlayer(QObject *parent = nullptr);
    ~TvPlayer() override;

    Q_INVOKABLE void stop() override;
    void playFile(const QString &path) override;
    void playBuffer(std::shared_ptr<satip::TsBuffer> buffer) override;

    bool videoRunning() const override { return m_videoRunning; }
    QString videoInfo() const override { return m_videoInfo; }
    QVariantList audioTracks() const { return m_audioTracks; }
    QVariantList subtitleTracks() const { return m_subtitleTracks; }
    int volume() const { return m_volume; }
    void setVolume(int volume);
    bool muted() const { return m_muted; }
    void setMuted(bool muted);
    bool silent() const { return m_silent; }
    void setSilent(bool silent);

    QString aspect() const { return m_aspect; }
    void setAspect(const QString &aspect);
    bool fill() const { return m_fill; }
    void setFill(bool fill);
    int zoom() const { return m_zoom; }
    void setZoom(int zoom);
    QString deinterlace() const { return m_deinterlace; }
    void setDeinterlace(const QString &mode);
    bool hardwareDecoding() const { return m_hardwareDecoding; }
    void setHardwareDecoding(bool on);
    QString audioLanguage() const { return m_audioLanguage; }
    void setAudioLanguage(const QString &code);
    QString subtitleLanguage() const { return m_subtitleLanguage; }
    void setSubtitleLanguage(const QString &code);
    QString audioDevice() const { return m_audioDevice; }
    void setAudioDevice(const QString &device);
    Q_INVOKABLE QVariantList audioDevices() const;
    Q_INVOKABLE static QString ffmpegVersion();
    // {code, name} of common broadcast languages, sorted by name.
    Q_INVOKABLE QVariantList languageChoices() const;

    // Back to the automatic aspect, no fill and no zoom.
    Q_INVOKABLE void resetPicture();

    // id 0 turns subtitles off.
    Q_INVOKABLE void selectAudio(int id);
    Q_INVOKABLE void selectSubtitle(int id);
    Q_INVOKABLE void cycleAudio();
    Q_INVOKABLE void cycleSubtitle();

    int timeshiftMinutes() const { return m_timeshiftMinutes; }
    void setTimeshiftMinutes(int minutes);
    bool paused() const { return m_paused; }
    void setPaused(bool paused);
    double position() const { return m_position; }
    double bufferStart() const { return 0; }
    double bufferEnd() const { return m_live ? m_duration : 0; }
    double duration() const { return m_live ? 0 : m_duration; }
    bool live() const { return m_live; }
    double behindLive() const { return m_live ? qMax(0.0, m_duration - m_position) : 0; }
    Q_INVOKABLE void seekBy(double seconds);
    Q_INVOKABLE void seekTo(double seconds);
    Q_INVOKABLE void goLive();

    // For VideoView: the newest picture, and its size with the pixel aspect.
    QImage takeFrame();
    QSize displaySize() const;
    // The subtitle over the picture, scaled to it; null when none.
    QImage subtitleImage() const;

    // player::Host, called from the player's threads.
    std::unique_ptr<player::Sound> makeSound() override;
    void draw(const AVFrame *frame) override;
    void videoSize(int width, int height) override;
    void started(const std::string &info) override;
    void tracks(const std::vector<player::AudioTrack> &tracks, int selected) override;
    void failed(const std::string &message) override;
    std::unique_ptr<player::TeletextReader> makeTeletext() override;
    void subtitleTracks(const std::vector<player::SubtitleTrack> &tracks, int selected) override;
    void subtitle(const player::Subtitle &sub) override;

signals:
    void tracksChanged();
    void volumeChanged();
    void pictureChanged();
    void languagesChanged();
    void audioDeviceChanged();
    void timeshiftChanged();
    void playStateChanged();
    void positionChanged();
    // A new picture is there; VideoView redraws.
    void frameReady();

private:
    void begin(std::shared_ptr<TsSource> source, bool live);
    void setVideoRunning(bool running);
    void applyVolume();
    std::vector<std::string> languages() const;
    void refreshPosition();

    player::Player m_player{this};
    player::Converter m_converter;
    mutable QMutex m_frameMutex;
    QImage m_frame;
    QSize m_displaySize;
    QImage m_subtitle;
    QVariantList m_subtitleTracks;
    int m_subtitleSelected = -1;

    bool m_videoRunning = false;
    QString m_videoInfo;
    QVariantList m_audioTracks;
    int m_volume = 100;
    bool m_muted = false;
    bool m_silent = false;
    QString m_aspect = QStringLiteral("auto");
    bool m_fill = false;
    int m_zoom = 0;
    QString m_deinterlace = QStringLiteral("auto");
    bool m_hardwareDecoding = true;
    QString m_audioLanguage;
    QString m_subtitleLanguage;
    QString m_audioDevice = QStringLiteral("auto");
    int m_timeshiftMinutes = 30;
    bool m_paused = false;
    double m_position = 0;
    double m_duration = 0;
    bool m_live = false;
    QTimer m_positionTimer;
};
