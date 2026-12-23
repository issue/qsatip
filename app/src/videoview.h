// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "tvplayer.h"

#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

// Draws the pictures of a TvPlayer, with its aspect, fill and zoom.
class VideoView : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(TvPlayer *player READ player WRITE setPlayer NOTIFY playerChanged)

public:
    explicit VideoView(QQuickItem *parent = nullptr);

    TvPlayer *player() const { return m_player; }
    void setPlayer(TvPlayer *player);

signals:
    void playerChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;

private:
    QPointer<TvPlayer> m_player;
    QImage m_image;
    qint64 m_subtitleKey = 0;
};
