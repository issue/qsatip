// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The core classes as QML types. The core itself knows nothing of QML, so
// the iOS app can use it without Qt Quick.

#include "channelmodel.h"
#include "epgupdater.h"
#include "logos.h"
#include "mpvplayer.h"
#include "player.h"
#include "scancontroller.h"
#include "servermodel.h"
#include "teletextmodel.h"
#include "tvcontroller.h"

#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

struct TvForeign
{
    Q_GADGET
    QML_FOREIGN(TvController)
    QML_NAMED_ELEMENT(Tv)
    QML_SINGLETON
public:
    static TvController *create(QQmlEngine *, QJSEngine *) { return new TvController; }
};

struct PlayerForeign
{
    Q_GADGET
    QML_FOREIGN(Player)
    QML_ANONYMOUS
};

struct MpvPlayerForeign
{
    Q_GADGET
    QML_FOREIGN(MpvPlayer)
    QML_NAMED_ELEMENT(MpvPlayer)
};

struct ChannelModelForeign
{
    Q_GADGET
    QML_FOREIGN(ChannelModel)
    QML_NAMED_ELEMENT(ChannelModel)
    QML_UNCREATABLE("Owned by TvController")
};

struct EpgUpdaterForeign
{
    Q_GADGET
    QML_FOREIGN(EpgUpdater)
    QML_NAMED_ELEMENT(EpgUpdater)
    QML_UNCREATABLE("Owned by TvController")
};

struct LogoProviderForeign
{
    Q_GADGET
    QML_FOREIGN(LogoProvider)
    QML_NAMED_ELEMENT(LogoProvider)
    QML_UNCREATABLE("Owned by TvController")
};

struct ScanControllerForeign
{
    Q_GADGET
    QML_FOREIGN(ScanController)
    QML_NAMED_ELEMENT(ScanController)
    QML_UNCREATABLE("Owned by TvController")
};

struct ServerModelForeign
{
    Q_GADGET
    QML_FOREIGN(ServerModel)
    QML_NAMED_ELEMENT(ServerModel)
    QML_UNCREATABLE("Owned by TvController")
};

struct TeletextModelForeign
{
    Q_GADGET
    QML_FOREIGN(TeletextModel)
    QML_NAMED_ELEMENT(TeletextModel)
    QML_UNCREATABLE("from Tv.teletext")
};
