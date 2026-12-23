// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHostAddress>
#include <QNetworkInterface>

namespace satip {

// The interface whose IPv4 subnet holds the address; invalid when none does,
// which leaves the choice to the OS.
inline QNetworkInterface interfaceReaching(const QHostAddress &address)
{
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        if (!iface.flags().testFlag(QNetworkInterface::IsUp))
            continue;
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol && entry.prefixLength() > 0
                && address.isInSubnet(entry.ip(), entry.prefixLength()))
                return iface;
        }
    }
    return {};
}

// Where to join a group: the interface named in the options, else the one
// that reaches the server.
template<typename Options>
QNetworkInterface multicastInterface(const Options &options)
{
    if (!options.multicastInterface.isEmpty())
        return QNetworkInterface::interfaceFromName(options.multicastInterface);
    if (options.host.isEmpty())
        return {};
    return interfaceReaching(QHostAddress(options.host));
}

}
