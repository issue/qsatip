// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "updater.h"

#include <QLoggingCategory>

#include <functional>

#import <Sparkle/Sparkle.h>

Q_LOGGING_CATEGORY(lcUpdater, "qsatip.updater")

@interface UpdaterDelegate : NSObject <SPUUpdaterDelegate>
@property (nonatomic) std::function<void()> ready;
@property (nonatomic, copy) void (^installHandler)(void);
@end

@implementation UpdaterDelegate
- (BOOL)updater:(SPUUpdater *)updater shouldPostponeRelaunchForUpdate:(SUAppcastItem *)item untilInvokingBlock:(void (^)(void))installHandler
{
    Q_UNUSED(updater)
    Q_UNUSED(item)
    self.installHandler = installHandler;
    self.ready();
    return YES;
}
@end

struct Updater::Private
{
    UpdaterDelegate *delegate = nil;
    SPUStandardUpdaterController *controller = nil;
    bool started = false;
};

Updater::Updater(QObject *parent) : QObject(parent), d(std::make_unique<Private>())
{
    d->delegate = [[UpdaterDelegate alloc] init];
    // Queued, as Sparkle wants its answer before the handler runs.
    d->delegate.ready = [this] {
        QMetaObject::invokeMethod(this, [this] { setWaiting(true); }, Qt::QueuedConnection);
    };
    d->controller = [[SPUStandardUpdaterController alloc] initWithStartingUpdater:NO
                                                                 updaterDelegate:d->delegate
                                                              userDriverDelegate:nil];
}

Updater::~Updater() = default;

bool Updater::available() const
{
    return true;
}

void Updater::install()
{
    if (!d->started) {
        NSError *error = nil;
        d->started = [d->controller.updater startUpdater:&error];
        if (!d->started) {
            qCWarning(lcUpdater) << "Sparkle did not start:" << QString::fromNSString(error.localizedDescription);
            return;
        }
    }
    [d->controller checkForUpdates:nil];
}

void Updater::restart()
{
    void (^handler)(void) = d->delegate.installHandler;
    d->delegate.installHandler = nil;
    setWaiting(false);
    if (handler)
        handler();
}

void Updater::setWaiting(bool waiting)
{
    if (waiting == m_waiting)
        return;
    m_waiting = waiting;
    emit waitingChanged();
}
