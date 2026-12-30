// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "webpage.h"

#include <QQuickItem>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// The HbbTV pages of a channel, over the picture.
class HbbTv : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    // Where the page wants the live picture, as fractions of the item; empty for none.
    Q_PROPERTY(QRectF picture READ picture NOTIFY pictureChanged)
    // The page plays a video of its own.
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    // 0 to 1, for the page's videos.
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)

public:
    // As the pages know them (CEA-2014).
    enum Key { Enter = 13, Left = 37, Up = 38, Right = 39, Down = 40, Zero = 48,
               Red = 403, Green = 404, Yellow = 405, Blue = 406,
               Rewind = 412, Stop = 413, Play = 415, FastForward = 417, Pause = 19, Back = 461, PlayPause = 463 };
    Q_ENUM(Key)

    explicit HbbTv(QQuickItem *parent = nullptr);

    static bool supported() { return WebPage::supported(); }
    bool active() const { return m_page != nullptr; }
    QRectF picture() const { return m_picture; }
    bool playing() const { return m_playing; }
    double volume() const { return m_volume; }
    void setVolume(double volume);

    // The channel's start page. False when it has none.
    Q_INVOKABLE bool open(const QVariantMap &applications);
    Q_INVOKABLE void close();
    Q_INVOKABLE void press(int key);

signals:
    void activeChanged();
    void pictureChanged();
    void playingChanged();
    void volumeChanged();
    void failed();

protected:
    void itemChange(ItemChange change, const ItemChangeData &data) override;

private:
    void handle(const QByteArray &json);
    void place();
    void setPicture(const QRectF &picture);
    void setPlaying(bool playing);

    std::unique_ptr<WebPage> m_page;
    QMetaObject::Connection m_frames;
    QRectF m_rect;
    QRectF m_picture{0, 0, 1, 1};
    double m_volume = 1;
    bool m_playing = false;
    bool m_shown = false;
    bool m_pressed = false; // a key since the start
    QTimer m_firstKey;
};
