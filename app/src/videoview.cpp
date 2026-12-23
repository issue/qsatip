// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "videoview.h"

#include <QQuickWindow>
#include <QSGSimpleTextureNode>

using namespace Qt::StringLiterals;

VideoView::VideoView(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
}

void VideoView::setPlayer(TvPlayer *player)
{
    if (player == m_player)
        return;
    if (m_player)
        disconnect(m_player, nullptr, this, nullptr);
    m_player = player;
    if (player) {
        connect(player, &TvPlayer::frameReady, this, &QQuickItem::update);
        connect(player, &TvPlayer::pictureChanged, this, &QQuickItem::update);
    }
    emit playerChanged();
    update();
}

QSGNode *VideoView::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGSimpleTextureNode *>(old);
    if (!m_player) {
        delete node;
        return nullptr;
    }
    // A new picture, or none after stop().
    QImage image = m_player->takeFrame();
    const bool fresh = !image.isNull();
    if (fresh)
        m_image = std::move(image);
    else if (!m_player->videoRunning())
        m_image = {};
    if (m_image.isNull() || width() <= 0 || height() <= 0) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = new QSGSimpleTextureNode;
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
    }
    if (fresh || !node->texture())
        node->setTexture(window()->createTextureFromImage(m_image));

    // The picture's shape: from the stream, or as chosen.
    QSizeF shape = m_player->displaySize();
    if (shape.isEmpty())
        shape = m_image.size();
    const QString aspect = m_player->aspect();
    if (aspect == u"16:9")
        shape = {16, 9};
    else if (aspect == u"4:3")
        shape = {4, 3};
    else if (aspect == u"21:9")
        shape = {2.35, 1};

    const QSizeF area = size();
    QSizeF picture = area;
    if (aspect != u"stretch") {
        // Fit inside, or with fill cover the whole item.
        picture = shape.scaled(area, m_player->fill() ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio);
    }
    picture *= 1.0 + m_player->zoom() / 10.0;
    const QRectF target(QPointF((area.width() - picture.width()) / 2, (area.height() - picture.height()) / 2), picture);
    // What sticks out is cut off, from the picture as from the item.
    const QRectF shown = target.intersected(QRectF(QPointF(0, 0), area));
    const QSizeF scale(m_image.width() / target.width(), m_image.height() / target.height());
    const QRectF source((shown.x() - target.x()) * scale.width(), (shown.y() - target.y()) * scale.height(),
                        shown.width() * scale.width(), shown.height() * scale.height());
    node->setRect(shown);
    node->setSourceRect(source);
    return node;
}
