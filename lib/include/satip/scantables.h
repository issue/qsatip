// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/satip_export.h>
#include <satip/tunerequest.h>

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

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

struct SATIP_EXPORT SatellitePosition
{
    int orbital = 0;   // tenths of a degree, east positive
    QStringList files; // the satellites there, "Astra-1M-19.2E"
};

// A copy of dtv-scan-tables: folders holding dvb-s, dvb-t and dvb-c. With
// several roots, a file in an earlier one wins (a downloaded update over the
// bundled copy).
class SATIP_EXPORT ScanTables
{
public:
    explicit ScanTables(const QStringList &roots = {});

    bool isEmpty() const;
    QList<SatellitePosition> satellites() const; // east to west
    // All transponders at a position, from every file there, without repeats.
    QList<ScanTableEntry> satelliteEntries(int orbital, int src) const;
    // File names in "dvb-t" or "dvb-c": "de-Berlin", "at-All".
    QStringList regions(const QString &folder) const;
    QList<ScanTableEntry> entries(const QString &folder, const QString &file, int src = 1) const;

    // "Astra-1M-19.2E" -> 192, "Thor-5-0.8W" -> -8.
    static std::optional<int> orbitalFromName(QStringView name);
    // 192 -> "19.2°E".
    static QString positionName(int orbital);

private:
    QString path(const QString &folder, const QString &file) const;
    QStringList m_roots;
};

}
