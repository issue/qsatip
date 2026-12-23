// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/serverdescription.h>

#include <QXmlStreamReader>

namespace satip {

namespace {

QUrl resolve(const QUrl &base, const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return {};
    return base.resolved(QUrl(trimmed));
}

DeviceIcon readIcon(QXmlStreamReader &xml, const QUrl &base)
{
    DeviceIcon icon;
    while (xml.readNextStartElement()) {
        const auto name = xml.name();
        const QString text = xml.readElementText(QXmlStreamReader::SkipChildElements).trimmed();
        if (name == u"mimetype")
            icon.mimeType = text;
        else if (name == u"width")
            icon.width = text.toInt();
        else if (name == u"height")
            icon.height = text.toInt();
        else if (name == u"depth")
            icon.depth = text.toInt();
        else if (name == u"url")
            icon.url = resolve(base, text);
    }
    return icon;
}

void readDevice(QXmlStreamReader &xml, const QUrl &base, ServerDescription &d)
{
    while (xml.readNextStartElement()) {
        const auto name = xml.name();
        if (name == u"iconList") {
            while (xml.readNextStartElement()) {
                if (xml.name() == u"icon")
                    d.icons.append(readIcon(xml, base));
                else
                    xml.skipCurrentElement();
            }
            continue;
        }
        if (name == u"deviceList" || name == u"serviceList") {
            xml.skipCurrentElement();
            continue;
        }

        const QString text = xml.readElementText(QXmlStreamReader::SkipChildElements).trimmed();
        if (name == u"deviceType")
            d.deviceType = text;
        else if (name == u"friendlyName")
            d.friendlyName = text;
        else if (name == u"manufacturer")
            d.manufacturer = text;
        else if (name == u"manufacturerURL")
            d.manufacturerUrl = resolve(base, text);
        else if (name == u"modelDescription")
            d.modelDescription = text;
        else if (name == u"modelName")
            d.modelName = text;
        else if (name == u"modelNumber")
            d.modelNumber = text;
        else if (name == u"modelURL")
            d.modelUrl = resolve(base, text);
        else if (name == u"serialNumber")
            d.serialNumber = text;
        else if (name == u"UDN")
            d.udn = text;
        else if (name == u"presentationURL")
            d.presentationUrl = resolve(base, text);
        else if (name == u"X_SATIPCAP")
            d.capabilitiesText = text;
        else if (name == u"X_SATIPM3U")
            d.m3uUrl = resolve(base, text);
    }
}

}

QList<Capability> parseSatIpCap(QStringView value)
{
    QList<Capability> caps;
    for (QStringView entry : value.split(u',', Qt::SkipEmptyParts)) {
        entry = entry.trimmed();
        const qsizetype dash = entry.lastIndexOf(u'-');
        if (dash <= 0)
            continue;
        const auto system = parseDeliverySystem(entry.left(dash));
        bool ok = false;
        const int count = entry.mid(dash + 1).toInt(&ok);
        if (!system || !ok || count < 0)
            continue;
        caps.append({*system, count});
    }
    return caps;
}

int ServerDescription::frontendCount() const
{
    int n = 0;
    for (const Capability &c : capabilities)
        n += c.frontends;
    return n;
}

std::optional<ServerDescription> parseServerDescription(const QByteArray &data, const QUrl &baseUrl, QString *error)
{
    QXmlStreamReader xml(data);
    ServerDescription d;
    bool haveDevice = false;

    if (xml.readNextStartElement() && xml.name() == u"root") {
        bool ok = false;
        const int configId = xml.attributes().value(u"configId").toInt(&ok);
        if (ok)
            d.configId = configId;
        while (xml.readNextStartElement()) {
            if (xml.name() == u"device" && !haveDevice) {
                readDevice(xml, baseUrl, d);
                haveDevice = true;
            } else {
                xml.skipCurrentElement();
            }
        }
    }

    if (xml.hasError() || !haveDevice) {
        if (error)
            *error = xml.hasError() ? xml.errorString() : QStringLiteral("no device element");
        return std::nullopt;
    }

    if (d.udn.startsWith(QLatin1String("uuid:"), Qt::CaseInsensitive))
        d.uuid = d.udn.mid(5).trimmed().toLower();
    d.capabilities = parseSatIpCap(d.capabilitiesText);
    return d;
}

}
