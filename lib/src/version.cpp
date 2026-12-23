// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/version.h>

namespace satip {

QString version()
{
    return QStringLiteral(SATIP_VERSION_STRING);
}

}
