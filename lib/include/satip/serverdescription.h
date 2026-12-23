// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/satip_export.h>
#include <satip/tunerequest.h>

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>

#include <optional>

namespace satip {

struct SATIP_EXPORT Capability
{
    DeliverySystem system = DeliverySystem::DvbS2;
    int frontends = 0;

    bool operator==(const Capability &o) const { return system == o.system && frontends == o.frontends; }
};

// X_SATIPCAP, for example "DVBS2-8,DVBT-4". Entries that do not parse are skipped.
SATIP_EXPORT QList<Capability> parseSatIpCap(QStringView value);

struct SATIP_EXPORT DeviceIcon
{
    QString mimeType;
    int width = 0;
    int height = 0;
    int depth = 0;
    QUrl url;
};

// The device description (spec 3.4). URLs are resolved against the URL the
// description came from.
struct SATIP_EXPORT ServerDescription
{
    int configId = -1;
    QString deviceType;
    QString friendlyName;
    QString manufacturer;
    QUrl manufacturerUrl;
    QString modelDescription;
    QString modelName;
    QString modelNumber;
    QUrl modelUrl;
    QString serialNumber;
    QString udn;
    QString uuid; // from UDN, lower case
    QList<DeviceIcon> icons;
    QUrl presentationUrl;
    QString capabilitiesText;
    QList<Capability> capabilities;
    QUrl m3uUrl;

    int frontendCount() const;
};

SATIP_EXPORT std::optional<ServerDescription> parseServerDescription(const QByteArray &xml, const QUrl &baseUrl,
                                                                     QString *error = nullptr);

}
