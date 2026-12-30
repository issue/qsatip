// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QString>

#include <functional>

class QObject;

// Writes small files one after another on a thread of its own, as storage can
// take seconds and the caller moves the live stream.
namespace DiskWriter {
// failed gets the error, on the context's thread.
void write(const QString &path, const QByteArray &data, QObject *context = nullptr,
           std::function<void(const QString &)> failed = {});
void remove(const QString &path);
// Until all is written; before one of the files is read.
void wait();
}
