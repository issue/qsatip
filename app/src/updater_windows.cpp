// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "updater.h"

#include <QCoreApplication>
#include <QLoggingCategory>
#include <QThread>

#include <sigupdate.h>

#include <functional>

Q_LOGGING_CATEGORY(lcUpdater, "qsatip.updater")

struct Updater::Private
{
    sigupdate *update = nullptr;
    std::unique_ptr<QThread> thread;
};

namespace {

void SIGUPDATE_CALL onProgress(void *user, int percent)
{
    (*static_cast<std::function<void(int)> *>(user))(percent);
}

}

Updater::Updater(QObject *parent) : QObject(parent), d(std::make_unique<Private>())
{
    d->update = sigupdate_new(QSATIP_SIGUPDATE_FEED, QSATIP_SIGUPDATE_KEY, "qsatip",
                              QCoreApplication::applicationVersion().toUtf8().constData(), nullptr);
}

Updater::~Updater()
{
    if (d->thread) {
        sigupdate_cancel(d->update);
        d->thread->wait();
    }
    sigupdate_free(d->update);
}

bool Updater::available() const
{
    return d->update;
}

void Updater::install()
{
    if (!d->update || m_busy || m_waiting)
        return;
    if (d->thread)
        d->thread->wait();
    setState(true, false, tr("Downloading…"));
    d->thread.reset(QThread::create([this] {
        std::function<void(int)> progress = [this](int percent) {
            QMetaObject::invokeMethod(this, [this, percent] { setState(true, false, tr("Downloading… %1 %").arg(percent)); });
        };
        int result = sigupdate_check(d->update);
        if (result == SIGUPDATE_OK)
            result = sigupdate_download(d->update, onProgress, &progress);
        QMetaObject::invokeMethod(this, [this, result] {
            if (result == SIGUPDATE_OK) {
                setState(false, true);
                return;
            }
            qCWarning(lcUpdater) << "update failed:" << result;
            setState(false, false,
                     result == SIGUPDATE_NO_UPDATE ? tr("You have the newest version.")
                     : result == SIGUPDATE_ERROR_SIGNATURE || result == SIGUPDATE_ERROR_FEED
                         ? tr("The update is damaged or not from QSatIP. It was not installed.")
                         : tr("The update could not be downloaded."));
        });
    }));
    d->thread->start();
}

bool Updater::restart()
{
    const int result = sigupdate_install(d->update, nullptr);
    if (result != SIGUPDATE_OK) {
        qCWarning(lcUpdater) << "installer did not start:" << result;
        setState(false, false, tr("The installer did not start."));
        return false;
    }
    setState(false, false);
    QMetaObject::invokeMethod(qApp, &QCoreApplication::quit, Qt::QueuedConnection);
    return true;
}

void Updater::setState(bool busy, bool waiting, const QString &status)
{
    m_busy = busy;
    m_waiting = waiting;
    m_status = status;
    emit changed();
}
