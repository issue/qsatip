// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/tsbuffer.h>

#include <QObject>
#include <QString>

#include <memory>

// The player TvController drives: TvPlayer on the desktop. The iOS and
// Android apps play streams themselves (TvController::streamReady) and set
// none.
class Player : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // A recording or another file.
    virtual void playFile(const QString &path) = 0;
    // Live TV, read from a stream's buffer.
    virtual void playBuffer(std::shared_ptr<satip::TsBuffer> buffer) = 0;
    virtual void stop() = 0;
    virtual bool videoRunning() const = 0;
    virtual QString videoInfo() const = 0;

signals:
    void videoRunningChanged();
    void videoInfoChanged();
    void playbackError(const QString &message);
};
