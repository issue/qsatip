// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands.h"

#include <satip/discovery.h>

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QTextStream>
#include <QTimer>

using namespace satip;

namespace {

QString capabilities(const ServerInfo &s)
{
    QStringList parts;
    for (const Capability &c : s.description.capabilities)
        parts.append(QStringLiteral("%1-%2").arg(toQueryValue(c.system).toUpper()).arg(c.frontends));
    return parts.isEmpty() ? s.description.capabilitiesText : parts.join(u',');
}

void print(QTextStream &out, const ServerInfo &s)
{
    out << s.displayName() << '\n';
    out << "  uuid:      " << s.uuid << '\n';
    out << "  location:  " << s.location.toString() << '\n';
    for (const QUrl &url : s.locations) {
        if (url != s.location)
            out << "  also at:   " << url.toString() << '\n';
    }
    const ServerDescription &d = s.description;
    if (!d.manufacturer.isEmpty() || !d.modelName.isEmpty())
        out << "  model:     " << QStringList{d.manufacturer, d.modelName, d.modelNumber}.join(u' ').simplified() << '\n';
    out << "  tuners:    " << capabilities(s) << '\n';
    if (d.m3uUrl.isValid())
        out << "  channels:  " << d.m3uUrl.toString() << '\n';
    if (!s.serverHeader.isEmpty())
        out << "  server:    " << s.serverHeader << '\n';
    if (s.bootId)
        out << "  boot id:   " << *s.bootId << '\n';
    if (s.deviceId)
        out << "  device id: " << *s.deviceId << '\n';
    if (s.manual)
        out << "  added by hand\n";
    out.flush();
}

}

int runDiscover(QCoreApplication &app, const QStringList &arguments)
{
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Find SAT>IP servers on the local network."));
    parser.addHelpOption();
    parser.addPositionalArgument(QStringLiteral("discover"), QString());
    const QCommandLineOption timeout({QStringLiteral("t"), QStringLiteral("timeout")},
                                     QStringLiteral("Seconds to wait for answers (default 3)."),
                                     QStringLiteral("seconds"), QStringLiteral("3"));
    const QCommandLineOption watch({QStringLiteral("w"), QStringLiteral("watch")},
                                   QStringLiteral("Keep running and print servers as they come and go."));
    const QCommandLineOption server({QStringLiteral("s"), QStringLiteral("server")},
                                    QStringLiteral("Also query this server directly (IP, host:port or URL). Repeatable."),
                                    QStringLiteral("address"));
    const QCommandLineOption iface({QStringLiteral("i"), QStringLiteral("interface")},
                                   QStringLiteral("Only use this network interface. Repeatable."),
                                   QStringLiteral("name"));
    parser.addOptions({timeout, watch, server, iface});
    parser.process(arguments);

    bool ok = false;
    const double seconds = parser.value(timeout).toDouble(&ok);
    if (!ok || seconds <= 0) {
        QTextStream(stderr) << "Bad timeout: " << parser.value(timeout) << '\n';
        return 2;
    }

    Discovery::Options options;
    options.interfaces = parser.values(iface);
    Discovery discovery(options);
    QTextStream out(stdout);
    const bool watching = parser.isSet(watch);

    if (watching) {
        QObject::connect(&discovery, &Discovery::serverAdded, &app, [&out](const ServerInfo &s) {
            out << "+ ";
            print(out, s);
        });
        QObject::connect(&discovery, &Discovery::serverChanged, &app, [&out](const ServerInfo &s) {
            out << "* ";
            print(out, s);
        });
        QObject::connect(&discovery, &Discovery::serverRemoved, &app, [&out](const QString &uuid) {
            out << "- " << uuid << '\n';
            out.flush();
        });
    }
    // Without --watch, stop once the timeout passed and every server given
    // with --server answered or failed.
    const QStringList manual = parser.values(server);
    int pending = int(manual.size());
    bool timedOut = false;
    auto maybeQuit = [&] {
        if (!watching && timedOut && pending == 0)
            app.quit();
    };
    QObject::connect(&discovery, &Discovery::manualServerAdded, &app, [&](const QString &, const ServerInfo &) {
        --pending;
        maybeQuit();
    });
    QObject::connect(&discovery, &Discovery::manualServerFailed, &app, [&](const QString &address, const Error &e) {
        QTextStream(stderr) << address << ": " << e.message << '\n';
        --pending;
        maybeQuit();
    });

    discovery.start();
    for (const QString &address : manual)
        discovery.addManualServer(address);

    if (watching)
        return app.exec();

    QTimer::singleShot(int(seconds * 1000), &app, [&] {
        timedOut = true;
        maybeQuit();
    });
    app.exec();

    const QList<ServerInfo> servers = discovery.servers();
    if (servers.isEmpty()) {
        QTextStream(stderr) << "No servers found.\n";
        return 1;
    }
    for (int i = 0; i < servers.size(); ++i) {
        if (i)
            out << '\n';
        print(out, servers[i]);
    }
    return 0;
}
