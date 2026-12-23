// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

struct mpv_handle;

// libmpv: playback, tracks, picture settings and the timeshift buffer. The
// picture is drawn by a view: MpvView on the desktop, a Metal layer on iOS.
class MpvPlayer : public QObject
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
    // mpv's device name, "auto" for the system default.
    Q_PROPERTY(QString audioDevice READ audioDevice WRITE setAudioDevice NOTIFY audioDeviceChanged)
    // Timeshift: how many minutes of live TV are kept on disk; 0 keeps a
    // short buffer in memory only. Applies from the next channel.
    Q_PROPERTY(int timeshiftMinutes READ timeshiftMinutes WRITE setTimeshiftMinutes NOTIFY timeshiftChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY playStateChanged)
    // Seconds on the stream's clock; the buffered range is what can be sought.
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double bufferStart READ bufferStart NOTIFY positionChanged)
    Q_PROPERTY(double bufferEnd READ bufferEnd NOTIFY positionChanged)
    // Seconds of a file; 0 for live TV.
    Q_PROPERTY(bool live READ live NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY positionChanged)
    // How far playback is behind the newest buffered picture.
    Q_PROPERTY(double behindLive READ behindLive NOTIFY positionChanged)

public:
    explicit MpvPlayer(QObject *parent = nullptr);
    ~MpvPlayer() override;

    // Options that must be set before mpv starts, such as "vo" and "wid".
    void setOption(const char *name, const char *value);
    // Starts mpv; done on first use. Views call it before they draw.
    void initialize();
    mpv_handle *handle() const { return m_mpv; }

    Q_INVOKABLE void load(const QString &url);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void command(const QStringList &args);
    Q_INVOKABLE void setMpvProperty(const QString &name, const QString &value);
    Q_INVOKABLE QString mpvProperty(const QString &name) const;

    bool videoRunning() const { return m_videoRunning; }
    QString videoInfo() const { return m_videoInfo; }
    QVariantList audioTracks() const { return m_audioTracks; }
    QVariantList subtitleTracks() const { return m_subtitleTracks; }
    int volume() const { return m_volume; }
    void setVolume(int volume);
    bool muted() const { return m_muted; }
    void setMuted(bool muted);

    QString aspect() const { return m_aspect; }
    void setAspect(const QString &aspect);
    bool fill() const { return m_fill; }
    void setFill(bool fill);
    int zoom() const { return m_zoom; }
    void setZoom(int zoom);
    QString deinterlace() const { return m_deinterlace; }
    void setDeinterlace(const QString &mode);
    bool hardwareDecoding() const { return m_hwdec; }
    void setHardwareDecoding(bool on);
    QString audioLanguage() const { return m_audioLanguage; }
    void setAudioLanguage(const QString &code);
    QString subtitleLanguage() const { return m_subtitleLanguage; }
    void setSubtitleLanguage(const QString &code);
    QString audioDevice() const { return m_audioDevice; }
    void setAudioDevice(const QString &device);
    // {name, description} of the outputs mpv knows.
    Q_INVOKABLE QVariantList audioDevices() const;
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
    double bufferStart() const { return m_bufferStart; }
    double bufferEnd() const { return m_bufferEnd; }
    double duration() const { return m_live ? 0 : m_duration; }
    bool live() const { return m_live; }
    double behindLive() const { return m_live ? qMax(0.0, m_bufferEnd - m_position) : 0; }
    Q_INVOKABLE void seekBy(double seconds);
    Q_INVOKABLE void seekTo(double seconds);
    Q_INVOKABLE void goLive();

signals:
    void videoRunningChanged();
    void videoInfoChanged();
    void tracksChanged();
    void volumeChanged();
    void pictureChanged();
    void languagesChanged();
    void audioDeviceChanged();
    void playbackError(const QString &message);
    void timeshiftChanged();
    void playStateChanged();
    void positionChanged();

private:
    void handleEvents();
    void setVideoRunning(bool running);
    void refreshInfo();
    void refreshTracks();
    void applyLanguages();
    void applyCache();
    void refreshPosition();

    mpv_handle *m_mpv = nullptr;
    bool m_videoRunning = false;
    QString m_videoInfo;
    QVariantList m_audioTracks;
    QVariantList m_subtitleTracks;
    int m_volume = 100;
    bool m_muted = false;
    QString m_aspect = QStringLiteral("auto");
    bool m_fill = false;
    int m_zoom = 0;
    QString m_deinterlace = QStringLiteral("auto");
    bool m_hwdec = true;
    QString m_audioLanguage;
    QString m_subtitleLanguage;
    QString m_audioDevice = QStringLiteral("auto");
    int m_timeshiftMinutes = 30;
    bool m_paused = false;
    double m_position = 0;
    double m_bufferStart = 0;
    double m_bufferEnd = 0;
    double m_duration = 0;
    bool m_live = false;
    QTimer *m_positionTimer = nullptr;
    bool m_initialized = false;
};
