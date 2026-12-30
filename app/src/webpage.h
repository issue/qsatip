// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QRectF>
#include <QUrl>

#include <memory>

class QWindow;

// A page in the system's browser, see-through and on top of a window. HbbTV
// pages are 1280 pixels wide; they are scaled to the rectangle.
class WebPage : public QObject
{
    Q_OBJECT
public:
    static constexpr int Width = 1280;

    static bool supported();
    static std::unique_ptr<WebPage> create(QWindow *window);

    // Runs in every page before its own scripts.
    virtual void setStartScript(const QString &script) = 0;
    virtual void open(const QUrl &url) = 0;
    virtual void run(const QString &script) = 0;
    virtual void setRect(const QRectF &rect) = 0;
    virtual void setVisible(bool visible) = 0;

signals:
    // JSON from the start script.
    void message(const QByteArray &json);
    void failed(const QString &error);
};
