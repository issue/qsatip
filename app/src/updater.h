// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <memory>

// Installs new versions: with Sparkle on macOS, with sigupdate on Windows.
// Only in builds that have it on.
class Updater : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // Ready to install, until restart() is called.
    Q_PROPERTY(bool waiting READ waiting NOTIFY changed)
    // Progress or an error. Empty with Sparkle, which has its own window.
    Q_PROPERTY(QString status READ status NOTIFY changed)

public:
    explicit Updater(QObject *parent = nullptr);
    ~Updater() override;

    bool available() const;
    bool busy() const { return m_busy; }
    bool waiting() const { return m_waiting; }
    QString status() const { return m_status; }

    Q_INVOKABLE void install();
    Q_INVOKABLE void restart();
    Q_INVOKABLE void clearStatus();

signals:
    void changed();
    // The app quits now.
    void quitting();

private:
    void setState(bool busy, bool waiting, const QString &status = {});

    struct Private;
    std::unique_ptr<Private> d;
    bool m_busy = false;
    bool m_waiting = false;
    QString m_status;
};
