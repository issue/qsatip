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

}
