// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/satip_export.h>
#include <satip/tunerequest.h>

#include <QByteArray>
#include <QList>
#include <QString>

namespace satip {

struct SATIP_EXPORT ScanTableEntry
{
    QString name; // the [section] name
    TuneRequest tune;
};

// A dtv-scan-tables file in the dvbv5 format: "[name]" sections with
// KEY = VALUE lines. Entries SAT>IP cannot tune (ATSC, ISDB, DVB-S2 multistream
// without a stream id...) are left out. src is set for satellite entries.
SATIP_EXPORT QList<ScanTableEntry> parseDvbv5(const QByteArray &data, int src = 1, QStringList *warnings = nullptr);

}
