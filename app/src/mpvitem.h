// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QQuickFramebufferObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

struct mpv_handle;

// libmpv rendering into a Qt Quick item (OpenGL).
class MpvItem : public QQuickFramebufferObject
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

public:
    explicit MpvItem(QQuickItem *parent = nullptr);
    ~MpvItem() override;

    Renderer *createRenderer() const override;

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

signals:
    void videoRunningChanged();
    void videoInfoChanged();
    void tracksChanged();
    void volumeChanged();
    void pictureChanged();
    void languagesChanged();
    void audioDeviceChanged();
    void playbackError(const QString &message);

private:
    void handleEvents();
    void setVideoRunning(bool running);
    void refreshInfo();
    void refreshTracks();
    void applyLanguages();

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

    friend class MpvRenderer;
};
