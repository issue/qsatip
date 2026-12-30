// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "logfile.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QStandardPaths>

#include <atomic>

namespace {

QMutex mutex;
QFile *logFile = nullptr;
std::atomic<QtMessageHandler> defaultHandler{nullptr};

void writeLog(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    {
        QMutexLocker lock(&mutex);
        if (logFile) {
            static const char *const names[] = {"debug", "warning", "critical", "fatal", "info"};
            const QString line = QStringLiteral("%1 %2 %3: %4\n")
                                     .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz")),
                                          QLatin1String(names[qBound(0, int(type), 4)]),
                                          QLatin1String(context.category ? context.category : "default"), message);
            logFile->write(line.toUtf8());
            logFile->flush();
        }
    }
    // Not set yet while the handler is being installed.
    if (const QtMessageHandler handler = defaultHandler)
        handler(type, context, message);
}

}

QString logFilePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/qsatip.log");
}

void writeLogFile(bool on)
{
    QFile *file = nullptr;
    if (on) {
        QDir().mkpath(QFileInfo(logFilePath()).path());
        file = new QFile(logFilePath());
        if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            delete file;
            file = nullptr;
        }
    }
    {
        QMutexLocker lock(&mutex);
        std::swap(file, logFile);
    }
    delete file;
    if (on && !defaultHandler)
        defaultHandler = qInstallMessageHandler(writeLog);
}
