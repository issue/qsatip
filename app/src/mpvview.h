// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "mpvplayer.h"

#include <QPointer>
#include <QQuickFramebufferObject>
#include <QtQml/qqmlregistration.h>

// Draws the picture of an MpvPlayer into a Qt Quick item (OpenGL).
class MpvView : public QQuickFramebufferObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(MpvPlayer *player READ player WRITE setPlayer NOTIFY playerChanged)

public:
    explicit MpvView(QQuickItem *parent = nullptr);

    MpvPlayer *player() const { return m_player; }
    void setPlayer(MpvPlayer *player);

    Renderer *createRenderer() const override;

signals:
    void playerChanged();

private:
    QPointer<MpvPlayer> m_player;
};
