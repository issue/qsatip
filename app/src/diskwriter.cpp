// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "diskwriter.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QSaveFile>
#include <QThreadPool>

namespace {
QThreadPool &pool()
{
    static QThreadPool pool;
    static const bool once = [] { pool.setMaxThreadCount(1); return true; }();
    Q_UNUSED(once)
    return pool;
}
}

void DiskWriter::write(const QString &path, const QByteArray &data, QObject *context,
                       std::function<void(const QString &)> failed)
{
    pool().start([path, data, context = QPointer<QObject>(context), failed = std::move(failed)] {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit())
            return;
        if (context && failed)
            QMetaObject::invokeMethod(context, [failed, error = file.errorString()] { failed(error); }, Qt::QueuedConnection);
    });
}

void DiskWriter::remove(const QString &path)
{
    pool().start([path] { QFile::remove(path); });
}

void DiskWriter::wait()
{
    pool().waitForDone();
}
