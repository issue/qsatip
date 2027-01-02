// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/discovery.h>

#include "logging.h"
#include "serverregistry.h"

#include <QNetworkAccessManager>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <QUdpSocket>

namespace satip {

QString ServerInfo::displayName() const
{
    if (!description.friendlyName.isEmpty())
        return description.friendlyName;
    return host();
}

void DescriptionFetcher::fetch(QNetworkAccessManager *nam, const QUrl &url, QObject *context, Callback callback,
                               int timeoutMs)
{
    QNetworkRequest request(url);
    request.setTransferTimeout(timeoutMs);
    QNetworkReply *reply = nam->get(request);
    QObject::connect(reply, &QNetworkReply::finished, context, [reply, url, callback = std::move(callback)] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->isOpen() ? reply->readAll() : QByteArray();
        Error error;
        if (reply->error() == QNetworkReply::OperationCanceledError || reply->error() == QNetworkReply::TimeoutError) {
            error.kind = Error::Kind::Timeout;
            error.message = QStringLiteral("timeout fetching %1").arg(url.toString());
            qCDebug(lcSsdp) << "fetch" << url << "timed out:" << reply->error() << reply->errorString();
        } else if (status >= 300) {
            error = Error::fromStatus(status, reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString(), body);
        } else if (reply->error() != QNetworkReply::NoError) {
            error.kind = Error::Kind::Network;
            error.message = reply->errorString();
            qCDebug(lcSsdp) << "fetch" << url << "failed:" << reply->error() << reply->errorString();
        }
        if (error.isError()) {
            callback(std::nullopt, error);
            return;
        }
        QString parseError;
        const auto description = parseServerDescription(body, url, &parseError);
        if (!description) {
            error.kind = Error::Kind::Protocol;
            error.message = QStringLiteral("bad description at %1: %2").arg(url.toString(), parseError);
            callback(std::nullopt, error);
            return;
        }
        callback(description, error);
    });
}

struct Discovery::Private
{
    struct Interface
    {
        QString name;
        int index = 0;
        QHostAddress address;
        int prefixLength = 24;
        QUdpSocket *search = nullptr;
    };

    Discovery *q;
    Options options;
    ServerRegistry registry;
    QNetworkAccessManager *nam = nullptr;
    QList<Interface> interfaces;
    QUdpSocket *notify = nullptr;
    QTimer expireTimer;
    QTimer pollTimer;
    QTimer researchTimer;
    // Until a server answers or after a failed send: rebuild the sockets and
    // search again, backing off.
    QTimer retryTimer;
    int retryDelayMs = 0;
    bool sendFailed = false;
    bool wasFailing = false;
    int failedSearches = 0;
    // Searches still to send after the first answer.
    int followUps = 0;
    QString interfaceSignature;
    bool running = false;

    bool foundAny() const;
    void planRetry();
    QList<Interface> suitableInterfaces() const;
    QString signatureOf(const QList<Interface> &list) const;
    void rebuildSockets();
    void closeSockets();
    void readDatagrams(QUdpSocket *socket, int knownInterface);
    void apply(const QList<ServerRegistry::Event> &events);
    void tryManual(const QString &address, const QList<QUrl> &candidates);
};

bool Discovery::Private::foundAny() const
{
    const QList<ServerInfo> list = registry.servers();
    return std::any_of(list.cbegin(), list.cend(), [](const ServerInfo &s) { return !s.manual; });
}

// macOS blocks local traffic until the user allows it in the local network
// prompt: some sends fail, others are dropped without an error, and the
// sockets may need to be made anew. While sends fail, search again every two
// seconds, so servers show up right after the user allows it. While nobody
// answers, back off to once a minute.
void Discovery::Private::planRetry()
{
    if (sendFailed) {
        if (!wasFailing)
            qCInfo(lcSsdp) << "search could not be sent, trying again every 2 s, after 30 s every 30 s";
        wasFailing = true;
        retryDelayMs = 0;
        // On iOS without the multicast entitlement it never works; there
        // servers come from NOTIFY alone.
        retryTimer.start(++failedSearches < 15 ? 2000 : 30000);
        return;
    }
    if (wasFailing)
        qCInfo(lcSsdp) << "search sent again";
    wasFailing = false;
    failedSearches = 0;
    if (foundAny()) {
        retryDelayMs = 0;
        // Answers get lost, and where NOTIFY can't be received (iOS without
        // the multicast entitlement) a lost one stays missing until the next
        // search, so search a few more times.
        if (followUps > 0) {
            --followUps;
            retryTimer.start(2000);
        }
        return;
    }
    retryDelayMs = retryDelayMs ? qMin(retryDelayMs * 2, 60000) : 2000;
    qCDebug(lcSsdp) << "no server answered yet, searching again in" << retryDelayMs << "ms";
    retryTimer.start(retryDelayMs);
}

QList<Discovery::Private::Interface> Discovery::Private::suitableInterfaces() const
{
    QList<Interface> list;
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        const bool loopback = flags.testFlag(QNetworkInterface::IsLoopBack);
        if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning))
            continue;
        if (loopback && !options.includeLoopback)
            continue;
        if (!loopback && (!flags.testFlag(QNetworkInterface::CanMulticast) || flags.testFlag(QNetworkInterface::IsPointToPoint)))
            continue;
        if (!options.interfaces.isEmpty() && !options.interfaces.contains(iface.name()))
            continue;
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            Interface i;
            i.name = iface.name();
            i.index = iface.index();
            i.address = entry.ip();
            i.prefixLength = entry.prefixLength() > 0 ? entry.prefixLength() : 24;
            list.append(i);
            break;
        }
    }
    return list;
}

QString Discovery::Private::signatureOf(const QList<Interface> &list) const
{
    QStringList parts;
    for (const Interface &i : list)
        parts.append(QStringLiteral("%1=%2/%3").arg(i.name, i.address.toString()).arg(i.prefixLength));
    return parts.join(u',');
}

void Discovery::Private::closeSockets()
{
    for (Interface &i : interfaces)
        delete i.search;
    interfaces.clear();
    delete notify;
    notify = nullptr;
}

void Discovery::Private::rebuildSockets()
{
    closeSockets();
    interfaces = suitableInterfaces();
    const QString signature = signatureOf(interfaces);
    if (signature != interfaceSignature)
        qCDebug(lcSsdp) << "interfaces:" << signature;
    interfaceSignature = signature;

    for (int n = 0; n < interfaces.size(); ++n) {
        Interface &i = interfaces[n];
        auto *socket = new QUdpSocket(q);
        if (!socket->bind(i.address, 0)) {
            qCWarning(lcSsdp) << "cannot bind search socket on" << i.name << socket->errorString();
            delete socket;
            continue;
        }
        socket->setMulticastInterface(QNetworkInterface::interfaceFromIndex(i.index));
        socket->setSocketOption(QAbstractSocket::MulticastTtlOption, 2);
        QObject::connect(socket, &QUdpSocket::readyRead, q, [this, socket, n] { readDatagrams(socket, n); });
        i.search = socket;
    }

    if (options.listenForNotify) {
        notify = new QUdpSocket(q);
        if (!notify->bind(QHostAddress::AnyIPv4, 1900, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
            qCWarning(lcSsdp) << "cannot listen on port 1900, relying on search only:" << notify->errorString();
            delete notify;
            notify = nullptr;
        } else {
            const QHostAddress group(QStringLiteral("239.255.255.250"));
            for (const Interface &i : std::as_const(interfaces)) {
                if (!notify->joinMulticastGroup(group, QNetworkInterface::interfaceFromIndex(i.index)))
                    qCWarning(lcSsdp) << "cannot join SSDP group on" << i.name << notify->errorString();
            }
            QObject::connect(notify, &QUdpSocket::readyRead, q, [this] { readDatagrams(notify, -1); });
        }
    }
}

void Discovery::Private::readDatagrams(QUdpSocket *socket, int knownInterface)
{
    // A slot connected to our signals may stop discovery and delete the socket.
    const QPointer<QUdpSocket> guard(socket);
    while (guard && socket->hasPendingDatagrams()) {
        const QNetworkDatagram datagram = socket->receiveDatagram();
        const auto msg = parseSsdpMessage(datagram.data());
        if (!msg)
            continue;

        const Interface *via = nullptr;
        if (knownInterface >= 0 && knownInterface < interfaces.size()) {
            via = &interfaces[knownInterface];
        } else {
            for (const Interface &i : std::as_const(interfaces)) {
                if (i.index == int(datagram.interfaceIndex())
                    || datagram.senderAddress().isInSubnet(i.address, i.prefixLength)) {
                    via = &i;
                    break;
                }
            }
        }

        qCDebug(lcSsdp) << "from" << datagram.senderAddress().toString() << "kind" << int(msg->kind) << "nts"
                        << int(msg->notifyType) << msg->usn << msg->location;
        apply(registry.handleMessage(*msg, via ? via->address : QHostAddress(), via ? via->prefixLength : 0,
                                     QDateTime::currentDateTimeUtc()));
    }
}

void Discovery::Private::apply(const QList<ServerRegistry::Event> &events)
{
    for (const ServerRegistry::Event &e : events) {
        switch (e.type) {
        case ServerRegistry::Event::Type::Added:
            if (const ServerInfo *info = registry.find(e.uuid)) {
                qCDebug(lcSsdp) << "server added" << info->displayName() << e.uuid << info->location;
                // The next search was planned when nobody had answered yet,
                // and can be a minute away.
                if (!info->manual && !sendFailed && followUps > 0 && retryTimer.remainingTime() > 2000) {
                    --followUps;
                    retryDelayMs = 0;
                    retryTimer.start(2000);
                }
                emit q->serverAdded(*info);
            }
            break;
        case ServerRegistry::Event::Type::Changed:
            if (const ServerInfo *info = registry.find(e.uuid))
                emit q->serverChanged(*info);
            break;
        case ServerRegistry::Event::Type::Removed:
            qCDebug(lcSsdp) << "server removed" << e.uuid;
            emit q->serverRemoved(e.uuid);
            break;
        case ServerRegistry::Event::Type::Fetch: {
            const QString uuid = e.uuid;
            const QUrl url = e.url;
            DescriptionFetcher::fetch(nam, url, q, [this, uuid, url](const std::optional<ServerDescription> &d, const Error &err) {
                if (d) {
                    if (!d->uuid.isEmpty() && d->uuid != uuid)
                        qCWarning(lcSsdp) << "UDN" << d->uuid << "differs from USN" << uuid;
                    apply(registry.descriptionFetched(uuid, url, *d, QDateTime::currentDateTimeUtc()));
                } else {
                    qCWarning(lcSsdp) << "description fetch failed:" << err.message;
                    apply(registry.descriptionFailed(uuid, url));
                }
            });
            break;
        }
        }
    }
}

void Discovery::Private::tryManual(const QString &address, const QList<QUrl> &candidates)
{
    // All candidates at once: a closed port can take until the timeout to fail.
    struct Probe
    {
        int remaining = 0;
        bool done = false;
        Error lastError;
    };
    auto probe = std::make_shared<Probe>();
    probe->remaining = int(candidates.size());
    for (const QUrl &url : candidates) {
        DescriptionFetcher::fetch(nam, url, q, [this, address, url, probe](const std::optional<ServerDescription> &d, const Error &err) {
            --probe->remaining;
            if (probe->done)
                return;
            if (d) {
                probe->done = true;
                QList<ServerRegistry::Event> events;
                const QString uuid = registry.addManual(url, *d, QDateTime::currentDateTimeUtc(), &events);
                apply(events);
                if (const ServerInfo *info = registry.find(uuid))
                    emit q->manualServerAdded(address, *info);
                return;
            }
            probe->lastError = err;
            if (probe->remaining == 0)
                emit q->manualServerFailed(address, probe->lastError);
        }, 4000);
    }
}

Discovery::Discovery(QObject *parent) : Discovery(Options{}, parent) {}

Discovery::Discovery(const Options &options, QObject *parent) : QObject(parent), d(std::make_unique<Private>())
{
    d->q = this;
    d->options = options;
    d->nam = new QNetworkAccessManager(this);

    d->expireTimer.setInterval(1000);
    connect(&d->expireTimer, &QTimer::timeout, this,
            [this] { d->apply(d->registry.expire(QDateTime::currentDateTimeUtc())); });

    d->pollTimer.setInterval(options.interfacePollMs);
    connect(&d->pollTimer, &QTimer::timeout, this, [this] {
        if (d->signatureOf(d->suitableInterfaces()) == d->interfaceSignature)
            return;
        qCInfo(lcSsdp) << "network interfaces changed, searching again";
        d->rebuildSockets();
        searchNow();
    });

    d->researchTimer.setInterval(options.researchIntervalMs);
    connect(&d->researchTimer, &QTimer::timeout, this, &Discovery::searchNow);

    d->retryTimer.setSingleShot(true);
    connect(&d->retryTimer, &QTimer::timeout, this, [this] {
        // A server answered: the sockets work, just search again.
        if (!d->sendFailed && d->foundAny()) {
            d->retryDelayMs = 0;
            searchNow();
            return;
        }
        d->rebuildSockets();
        searchNow();
    });
}

Discovery::~Discovery()
{
    d->closeSockets();
}

void Discovery::start()
{
    if (d->running)
        return;
    d->running = true;
    d->followUps = 3;
    d->rebuildSockets();
    d->expireTimer.start();
    d->pollTimer.start();
    d->researchTimer.start();
    searchNow();
}

void Discovery::stop()
{
    d->running = false;
    d->expireTimer.stop();
    d->pollTimer.stop();
    d->researchTimer.stop();
    d->retryTimer.stop();
    d->retryDelayMs = 0;
    d->wasFailing = false;
    d->failedSearches = 0;
    d->followUps = 0;
    d->closeSockets();
}

void Discovery::searchNow()
{
    if (!d->running)
        return;
    const QByteArray request = buildSearchRequest(2, "Qt/6 UPnP/1.1 libsatip/1.0");
    // Three copies within 100 ms (spec 3.3.4).
    for (int delay : {0, 40, 80}) {
        QTimer::singleShot(delay, this, [this, request, first = delay == 0, last = delay == 80] {
            if (first)
                d->sendFailed = false;
            for (const auto &i : std::as_const(d->interfaces)) {
                if (i.search && i.search->writeDatagram(request, d->options.searchAddress, d->options.searchPort) < 0) {
                    if (!d->wasFailing)
                        qCDebug(lcSsdp) << "search on" << i.name << "failed:" << i.search->errorString();
                    d->sendFailed = true;
                }
            }
            if (last && d->running)
                d->planRetry();
        });
    }
}

void Discovery::addManualServer(const QString &address)
{
    const QString trimmed = address.trimmed();
    QList<QUrl> candidates;
    if (trimmed.contains(QLatin1String("://"))) {
        candidates.append(QUrl(trimmed));
    } else {
        const QUrl probe(QStringLiteral("http://") + trimmed);
        if (probe.port() > 0) {
            candidates.append(QUrl(QStringLiteral("http://%1/desc.xml").arg(trimmed)));
        } else {
            candidates.append(QUrl(QStringLiteral("http://%1/desc.xml").arg(trimmed)));
            candidates.append(QUrl(QStringLiteral("http://%1:8875/desc.xml").arg(trimmed)));
        }
    }
    for (const QUrl &url : std::as_const(candidates)) {
        if (!url.isValid() || url.host().isEmpty()) {
            Error e;
            e.kind = Error::Kind::Protocol;
            e.message = QStringLiteral("not an address: %1").arg(address);
            emit manualServerFailed(address, e);
            return;
        }
    }
    d->tryManual(address, candidates);
}

void Discovery::removeManualServer(const QString &uuid)
{
    d->apply(d->registry.removeManual(uuid));
}

QList<ServerInfo> Discovery::servers() const
{
    return d->registry.servers();
}

std::optional<ServerInfo> Discovery::server(const QString &uuidOrHost) const
{
    if (const ServerInfo *info = d->registry.find(uuidOrHost.toLower()))
        return *info;
    for (const ServerInfo &info : d->registry.servers()) {
        for (const QUrl &url : info.locations) {
            if (url.host().compare(uuidOrHost, Qt::CaseInsensitive) == 0)
                return info;
        }
    }
    return std::nullopt;
}

}
