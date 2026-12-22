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
    void playbackError(const QString &message);

private:
    void handleEvents();
    void setVideoRunning(bool running);
    void refreshInfo();
    void refreshTracks();

    mpv_handle *m_mpv = nullptr;
    bool m_videoRunning = false;
    QString m_videoInfo;
    QVariantList m_audioTracks;
    QVariantList m_subtitleTracks;
    int m_volume = 100;
    bool m_muted = false;

    friend class MpvRenderer;
};
