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
    if (!m_player) {
        delete old;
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
        delete old;
        m_subtitleKey = 0;
        return nullptr;
    }
    // The picture, and over it the subtitle.
    QSGNode *root = old;
    if (!root) {
        root = new QSGNode;
        auto *picture = new QSGSimpleTextureNode;
        picture->setOwnsTexture(true);
        picture->setFiltering(QSGTexture::Linear);
        root->appendChildNode(picture);
    }
    auto *picture = static_cast<QSGSimpleTextureNode *>(root->firstChild());
    if (fresh || !picture->texture())
        picture->setTexture(window()->createTextureFromImage(m_image));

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
    QSizeF scaled = area;
    if (aspect != u"stretch") {
        // Fit inside, or with fill cover the whole item.
        scaled = shape.scaled(area, m_player->fill() ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio);
    }
    scaled *= 1.0 + m_player->zoom() / 10.0;
    const QRectF target(QPointF((area.width() - scaled.width()) / 2, (area.height() - scaled.height()) / 2), scaled);
    // What sticks out is cut off, from the picture as from the item: the
    // part shown, as fractions of the whole.
    const QRectF shown = target.intersected(QRectF(QPointF(0, 0), area));
    const QRectF part((shown.x() - target.x()) / target.width(), (shown.y() - target.y()) / target.height(),
                      shown.width() / target.width(), shown.height() / target.height());
    auto sourceRect = [&](QSizeF size) {
        return QRectF(part.x() * size.width(), part.y() * size.height(), part.width() * size.width(),
                      part.height() * size.height());
    };
    picture->setRect(shown);
    picture->setSourceRect(sourceRect(m_image.size()));

    const QImage subtitle = m_player->subtitleImage();
    auto *overlay = static_cast<QSGSimpleTextureNode *>(picture->nextSibling());
    if (subtitle.isNull()) {
        delete overlay;
        m_subtitleKey = 0;
    } else {
        if (!overlay) {
            overlay = new QSGSimpleTextureNode;
            overlay->setOwnsTexture(true);
            overlay->setFiltering(QSGTexture::Linear);
            root->appendChildNode(overlay);
        }
        if (subtitle.cacheKey() != m_subtitleKey) {
            overlay->setTexture(window()->createTextureFromImage(subtitle));
            m_subtitleKey = subtitle.cacheKey();
        }
        overlay->setRect(shown);
        overlay->setSourceRect(sourceRect(subtitle.size()));
    }
    return root;
}
