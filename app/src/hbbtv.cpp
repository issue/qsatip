// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hbbtv.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QQuickWindow>

using namespace Qt::StringLiterals;

Q_LOGGING_CATEGORY(lcHbbTv, "qsatip.hbbtv", QtInfoMsg)

HbbTv::HbbTv(QQuickItem *parent) : QQuickItem(parent)
{
    // The start page waits for the red key, which the user has already pressed.
    m_firstKey.setSingleShot(true);
    m_firstKey.setInterval(1500);
    connect(&m_firstKey, &QTimer::timeout, this, [this] {
        if (!m_pressed)
            press(Red);
    });
}

bool HbbTv::open(const QVariantMap &applications)
{
    close();
    const QUrl url(applications.value(u"start"_s).toString());
    if (url.isEmpty() || !window())
        return false;
    QFile file(u":/web/hbbtv.js"_s);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    m_page = WebPage::create(window());
    if (!m_page)
        return false;
    QJsonObject config = QJsonObject::fromVariantMap(applications);
    config[u"volume"_s] = m_volume;
    QString script = QString::fromUtf8(file.readAll());
    script.replace(u"@CONFIG@"_s, QString::fromUtf8(QJsonDocument(config).toJson(QJsonDocument::Compact)));
    m_page->setStartScript(script);
    // Not from inside the browser's callback: closing deletes the page.
    connect(m_page.get(), &WebPage::message, this, &HbbTv::handle, Qt::QueuedConnection);
    connect(m_page.get(), &WebPage::failed, this, [this](const QString &error) {
        qCWarning(lcHbbTv) << error;
        close();
        emit failed();
    }, Qt::QueuedConnection);
    m_frames = connect(window(), &QQuickWindow::afterAnimating, this, &HbbTv::place);
    m_rect = {};
    m_shown = m_pressed = false;
    place();
    qCInfo(lcHbbTv) << "open" << url.toString();
    m_page->open(url);
    emit activeChanged();
    return true;
}

void HbbTv::close()
{
    if (!m_page)
        return;
    qCDebug(lcHbbTv) << "close";
    disconnect(m_frames);
    m_firstKey.stop();
    m_page.reset();
    setPicture({0, 0, 1, 1});
    setPlaying(false);
    emit activeChanged();
}

void HbbTv::press(int key)
{
    if (!m_page)
        return;
    m_pressed = true;
    m_page->run(u"window.__qsatip && window.__qsatip.press(%1)"_s.arg(key));
}

void HbbTv::setVolume(double volume)
{
    if (volume == m_volume)
        return;
    m_volume = volume;
    if (m_page)
        m_page->run(u"window.__qsatip && window.__qsatip.setVolume(%1)"_s.arg(volume));
    emit volumeChanged();
}

void HbbTv::handle(const QByteArray &json)
{
    if (!m_page)
        return;
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    const QString type = o.value(u"type"_s).toString();
    if (type == u"picture") {
        const QJsonArray r = o.value(u"rect"_s).toArray();
        const QRectF rect(r.at(0).toDouble(), r.at(1).toDouble(), r.at(2).toDouble(), r.at(3).toDouble());
        setPicture(rect.intersected(QRectF(0, 0, 1, 1)));
        setPlaying(o.value(u"playing"_s).toBool());
    } else if (type == u"loaded") {
        qCDebug(lcHbbTv) << "loaded";
        // The volume may have changed since the script was set.
        m_page->run(u"window.__qsatip.setVolume(%1)"_s.arg(m_volume));
        if (!m_pressed)
            m_firstKey.start();
    } else if (type == u"dash") {
        QFile file(u":/web/dash.mediaplayer.min.js"_s);
        if (file.open(QIODevice::ReadOnly))
            m_page->run(QString::fromUtf8(file.readAll()) + u"\n;window.__qsatip.dashReady();"_s);
    } else if (type == u"close") {
        close();
    } else if (type == u"log") {
        qCDebug(lcHbbTv).noquote() << o.value(u"text"_s).toString();
    }
}

void HbbTv::itemChange(ItemChange change, const ItemChangeData &data)
{
    if (change == ItemVisibleHasChanged)
        place();
    else if (change == ItemSceneChange)
        close();
    QQuickItem::itemChange(change, data);
}

// The native view follows the item.
void HbbTv::place()
{
    if (!m_page)
        return;
    const QRectF rect = mapRectToScene(boundingRect());
    if (rect != m_rect && !rect.isEmpty()) {
        m_rect = rect;
        m_page->setRect(rect);
    }
    const bool shown = isVisible() && !rect.isEmpty();
    if (shown != m_shown) {
        m_shown = shown;
        m_page->setVisible(shown);
    }
}

void HbbTv::setPicture(const QRectF &picture)
{
    if (picture == m_picture)
        return;
    m_picture = picture;
    emit pictureChanged();
}

void HbbTv::setPlaying(bool playing)
{
    if (playing == m_playing)
        return;
    m_playing = playing;
    emit playingChanged();
}
