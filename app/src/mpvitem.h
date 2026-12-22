// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QQuickFramebufferObject>
#include <QtQml/qqmlregistration.h>

struct mpv_handle;

// libmpv rendering into a Qt Quick item (OpenGL).
class MpvItem : public QQuickFramebufferObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool videoRunning READ videoRunning NOTIFY videoRunningChanged)
    Q_PROPERTY(QString videoInfo READ videoInfo NOTIFY videoInfoChanged)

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

signals:
    void videoRunningChanged();
    void videoInfoChanged();
    void playbackError(const QString &message);

private:
    void handleEvents();
    void setVideoRunning(bool running);
    void refreshInfo();

    mpv_handle *m_mpv = nullptr;
    bool m_videoRunning = false;
    QString m_videoInfo;

    friend class MpvRenderer;
};
