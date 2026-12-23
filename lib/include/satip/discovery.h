// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/error.h>
#include <satip/satip_export.h>
#include <satip/serverdescription.h>

#include <QDateTime>
#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <memory>
#include <optional>

class QNetworkAccessManager;

namespace satip {

// A SAT>IP server, identified by the UUID from its USN (spec 3.3).
struct SATIP_EXPORT ServerInfo
{
    QString uuid;
    QUrl location;        // preferred description URL
    QList<QUrl> locations; // every description URL the server answered with
    QString serverHeader;
    std::optional<quint32> bootId;
    std::optional<quint32> configId;
    std::optional<int> deviceId;
    ServerDescription description;
    bool manual = false;
    QDateTime lastSeen;
    QDateTime expires; // invalid for manual servers

    QString host() const { return location.host(); }
    quint16 rtspPort() const { return 554; }
    QString displayName() const;
};

// Fetches and parses a desc.xml.
class SATIP_EXPORT DescriptionFetcher
{
public:
    using Callback = std::function<void(const std::optional<ServerDescription> &, const Error &)>;

    static void fetch(QNetworkAccessManager *nam, const QUrl &url, QObject *context, Callback callback,
                      int timeoutMs = 5000);
};

class ServerRegistry;

class SATIP_EXPORT Discovery : public QObject
{
    Q_OBJECT

public:
    struct Options
    {
        // Where M-SEARCH goes; tests point this at a unicast address.
        QHostAddress searchAddress{QStringLiteral("239.255.255.250")};
        quint16 searchPort = 1900;
        bool listenForNotify = true;
        bool includeLoopback = false;
        QStringList interfaces; // names to use; empty means all suitable ones
        int interfacePollMs = 5000;
        int researchIntervalMs = 10 * 60 * 1000;
    };

    explicit Discovery(QObject *parent = nullptr);
    explicit Discovery(const Options &options, QObject *parent = nullptr);
    ~Discovery() override;

    void start();
    void stop();
    void searchNow();

    // An IP, "host:port" or a full desc.xml URL. Without a port both 80 and
    // 8875 (SatPI) are tried. Manual servers never expire.
    void addManualServer(const QString &address);
    void removeManualServer(const QString &uuid);

    QList<ServerInfo> servers() const;
    // By UUID, or by host as given in the description URL.
    std::optional<ServerInfo> server(const QString &uuidOrHost) const;

signals:
    void serverAdded(const satip::ServerInfo &server);
    void serverChanged(const satip::ServerInfo &server);
    void serverRemoved(const QString &uuid);
    // The outcome of each addManualServer() call.
    void manualServerAdded(const QString &address, const satip::ServerInfo &server);
    void manualServerFailed(const QString &address, const satip::Error &error);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

}
