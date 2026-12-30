// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <memory>

// Installs new versions with Sparkle, in macOS builds that have it.
class Updater : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ available CONSTANT)
    // Ready to install, until restart() is called.
    Q_PROPERTY(bool waiting READ waiting NOTIFY waitingChanged)

public:
    explicit Updater(QObject *parent = nullptr);
    ~Updater() override;

    bool available() const;
    bool waiting() const { return m_waiting; }

    Q_INVOKABLE void install();
    Q_INVOKABLE void restart();

signals:
    void waitingChanged();

private:
    void setWaiting(bool waiting);

    struct Private;
    std::unique_ptr<Private> d;
    bool m_waiting = false;
};
