// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands.h"

#include <satip/discovery.h>
#include <satip/stream.h>

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <csignal>
#include <cstdio>

using namespace satip;

namespace {

std::atomic<bool> interrupted{false};

void onInterrupt(int)
{
    interrupted = true;
}

QTextStream &err()
{
    static QTextStream s(stderr);
    return s;
}

QString signalLine(const std::optional<SignalStatus> &s)
{
    if (!s)
        return QStringLiteral("no signal report");
    return QStringLiteral("fe %1  lock %2  level %3%  quality %4%")
        .arg(s->fe)
        .arg(s->lock ? 1 : 0)
        .arg(qRound(s->levelPercent()), 3)
        .arg(qRound(s->qualityPercent()), 3);
}

bool looksLikeUuid(const QString &s)
{
    return s.count(u'-') == 4 && s.size() == 36;
}

}

int runTune(QCoreApplication &app, const QStringList &arguments)
{
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Tune a server and record the stream."));
    parser.addHelpOption();
    parser.addPositionalArgument(QStringLiteral("server"),
                                 QStringLiteral("Host, host:port of RTSP, a UUID, or a full rtsp://, http:// or rtp:// URL."));
    parser.addPositionalArgument(QStringLiteral("query"),
                                 QStringLiteral("Tuning query, e.g. \"freq=538&msys=dvbt2&bw=8&pids=0,16,17\"."),
                                 QStringLiteral("[query]"));
    const QCommandLineOption output({QStringLiteral("o"), QStringLiteral("output")},
                                    QStringLiteral("Write the TS here; - for stdout."), QStringLiteral("file"));
    const QCommandLineOption seconds({QStringLiteral("s"), QStringLiteral("seconds")},
                                     QStringLiteral("How long to record (default 10)."), QStringLiteral("n"),
                                     QStringLiteral("10"));
    const QCommandLineOption retune(QStringLiteral("retune"),
                                    QStringLiteral("Switch to this query halfway through."), QStringLiteral("query"));
    const QCommandLineOption transport({QStringLiteral("t"), QStringLiteral("transport")},
                                       QStringLiteral("rtp (default), tcp, multicast or http."), QStringLiteral("name"));
    const QCommandLineOption port(QStringLiteral("rtsp-port"), QStringLiteral("RTSP port (default 554)."),
                                  QStringLiteral("port"));
    const QCommandLineOption httpPort(QStringLiteral("http-port"),
                                      QStringLiteral("HTTP port; found from the server description when left out."),
                                      QStringLiteral("port"));
    const QCommandLineOption clientPort(QStringLiteral("client-port"),
                                        QStringLiteral("First even UDP port to receive RTP on."),
                                        QStringLiteral("port"), QStringLiteral("0"));
    const QCommandLineOption group(QStringLiteral("group"),
                                   QStringLiteral("Multicast group to ask the server for."), QStringLiteral("address"));
    const QCommandLineOption groupPort(QStringLiteral("group-port"),
                                       QStringLiteral("Multicast RTP port to ask the server for."), QStringLiteral("port"));
    const QCommandLineOption ttl(QStringLiteral("ttl"), QStringLiteral("Multicast TTL to ask the server for."),
                                 QStringLiteral("n"));
    const QCommandLineOption iface(QStringLiteral("interface"),
                                   QStringLiteral("Network interface to join multicast groups on."),
                                   QStringLiteral("name"));
    const QCommandLineOption join(QStringLiteral("join"),
                                  QStringLiteral("Join this existing stream instead of setting one up."),
                                  QStringLiteral("stream-id"));
    const QCommandLineOption quiet({QStringLiteral("q"), QStringLiteral("quiet")},
                                   QStringLiteral("Print only the totals."));
    parser.addOptions({output, seconds, retune, transport, port, httpPort, clientPort, group, groupPort, ttl, iface, join,
                       quiet});
    parser.process(arguments);

    const QStringList args = parser.positionalArguments();
    if (args.isEmpty() || args.size() > 2) {
        err() << "Need a server and a query, or a URL. See --help.\n";
        return 2;
    }

    bool ok = false;
    const double duration = parser.value(seconds).toDouble(&ok);
    if (!ok || duration <= 0) {
        err() << "Bad --seconds value\n";
        return 2;
    }

    Stream::Options options;
    QString server = args[0];
    QString query = args.value(1);
    std::optional<quint16> httpPortValue;

    if (server.contains(QLatin1String("://"))) {
        const QUrl url(server);
        if (!url.isValid() || url.host().isEmpty()) {
            err() << "Bad URL: " << server << '\n';
            return 2;
        }
        const QString scheme = url.scheme().toLower();
        if (scheme == u"rtsp") {
            options.transport = Stream::Transport::RtpUnicast;
            options.rtspPort = quint16(url.port(554));
            if (const int id = url.path().indexOf(QLatin1String("stream=")); id >= 0)
                options.joinStreamId = url.path().mid(id + 7).toInt();
        } else if (scheme == u"http") {
            options.transport = Stream::Transport::Http;
            httpPortValue = quint16(url.port(80));
        } else if (scheme == u"rtp" || scheme == u"udp") {
            options.transport = Stream::Transport::MulticastReceive;
            options.multicastGroup = QHostAddress(url.host());
            options.multicastPort = quint16(url.port(0));
        } else {
            err() << "Unknown URL scheme: " << scheme << '\n';
            return 2;
        }
        if (query.isEmpty())
            query = url.query(QUrl::FullyEncoded);
        server = url.host();
    } else if (looksLikeUuid(server)) {
        Discovery discovery;
        discovery.start();
        QElapsedTimer t;
        t.start();
        while (!discovery.server(server) && t.elapsed() < 4000)
            QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 100);
        const auto info = discovery.server(server);
        if (!info) {
            err() << "Server " << server << " not found\n";
            return 1;
        }
        server = info->host();
        httpPortValue = quint16(info->location.port(80));
    } else {
        const int colon = server.lastIndexOf(u':');
        if (colon > 0 && server.count(u':') == 1) {
            options.rtspPort = quint16(server.mid(colon + 1).toUInt());
            server.truncate(colon);
        }
    }
    options.host = server;

    if (parser.isSet(transport)) {
        const QString name = parser.value(transport).toLower();
        if (name == u"rtp" || name == u"udp")
            options.transport = Stream::Transport::RtpUnicast;
        else if (name == u"tcp")
            options.transport = Stream::Transport::RtpTcp;
        else if (name == u"multicast")
            options.transport = Stream::Transport::RtpMulticast;
        else if (name == u"http")
            options.transport = Stream::Transport::Http;
        else {
            err() << "Unknown transport: " << name << '\n';
            return 2;
        }
    }
    if (parser.isSet(port))
        options.rtspPort = quint16(parser.value(port).toUInt());
    if (parser.isSet(httpPort))
        httpPortValue = quint16(parser.value(httpPort).toUInt());
    options.clientPort = quint16(parser.value(clientPort).toUInt());
    if (parser.isSet(group))
        options.multicastGroup = QHostAddress(parser.value(group));
    if (parser.isSet(groupPort))
        options.multicastPort = quint16(parser.value(groupPort).toUInt());
    if (parser.isSet(ttl))
        options.multicastTtl = parser.value(ttl).toInt();
    if (parser.isSet(join))
        options.joinStreamId = parser.value(join).toInt();
    options.multicastInterface = parser.value(iface);

    if (options.transport == Stream::Transport::Http && !httpPortValue) {
        // SatPI serves HTTP on its description port (8875), not on 80.
        Discovery discovery; // not started: only the description lookup
        std::optional<ServerInfo> found;
        bool done = false;
        QObject::connect(&discovery, &Discovery::manualServerAdded, &app, [&](const QString &, const ServerInfo &s) {
            found = s;
            done = true;
        });
        QObject::connect(&discovery, &Discovery::manualServerFailed, &app, [&] { done = true; });
        discovery.addManualServer(server);
        QElapsedTimer t;
        t.start();
        while (!done && t.elapsed() < 5000)
            QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 100);
        httpPortValue = found ? quint16(found->location.port(80)) : quint16(80);
    }
    if (httpPortValue)
        options.httpPort = *httpPortValue;

    QString parseError;
    const auto request = TuneRequest::fromQuery(query, &parseError);
    if (!request) {
        err() << "Bad query: " << parseError << '\n';
        return 2;
    }
    std::optional<TuneRequest> retuneRequest;
    if (parser.isSet(retune)) {
        retuneRequest = TuneRequest::fromQuery(parser.value(retune), &parseError);
        if (!retuneRequest) {
            err() << "Bad --retune query: " << parseError << '\n';
            return 2;
        }
    }

    QFile file;
    if (parser.isSet(output)) {
        const QString path = parser.value(output);
        const bool opened = path == u"-" ? file.open(stdout, QIODevice::WriteOnly)
                                         : (file.setFileName(path), file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        if (!opened) {
            err() << "Cannot write " << path << ": " << file.errorString() << '\n';
            return 1;
        }
    }

    const bool verbose = !parser.isSet(quiet);
    Stream stream(options);
    int exitCode = 0;
    QElapsedTimer playing;
    quint64 lastBytes = 0;

    QObject::connect(&stream, &Stream::readyRead, &app, [&] {
        const QByteArray data = stream.readAll();
        if (file.isOpen())
            file.write(data);
    });
    QObject::connect(&stream, &Stream::errorOccurred, &app, [&](const Error &e) {
        err() << "Error: " << e.message << '\n';
        err().flush();
    });
    QObject::connect(&stream, &Stream::aliveChanged, &app, [&](bool alive) {
        if (verbose && !alive && stream.state() == Stream::State::Playing) {
            err() << "Stream stopped sending\n";
            err().flush();
        }
    });
    QObject::connect(&stream, &Stream::retuned, &app, [&] {
        if (verbose) {
            err() << "Retuned\n";
            err().flush();
        }
    });

    QTimer report;
    report.setInterval(1000);
    QObject::connect(&report, &QTimer::timeout, &app, [&] {
        const StreamStatistics s = stream.statistics();
        const double mbit = double(s.bytes - lastBytes) * 8 / 1e6;
        lastBytes = s.bytes;
        if (verbose) {
            err() << QStringLiteral("%1s  %2  %3 Mbit/s  lost %4")
                         .arg((playing.elapsed() + 500) / 1000, 3)
                         .arg(signalLine(stream.signalStatus()))
                         .arg(mbit, 6, 'f', 2)
                         .arg(s.rtp.lost)
                  << '\n';
            err().flush();
        }
    });

    QObject::connect(&stream, &Stream::stateChanged, &app, [&](Stream::State state) {
        switch (state) {
        case Stream::State::Playing:
            if (playing.isValid())
                break; // set up again after the session was lost
            playing.start();
            if (verbose) {
                if (stream.streamId())
                    err() << "Playing stream " << *stream.streamId() << ", session " << stream.sessionId() << ", "
                          << stream.transportDescription() << '\n';
                else
                    err() << "Playing " << stream.transportDescription() << '\n';
                err().flush();
            }
            report.start();
            if (retuneRequest)
                QTimer::singleShot(int(duration * 500), &app, [&] { stream.retune(*retuneRequest); });
            QTimer::singleShot(int(duration * 1000), &app, [&] { stream.close(); });
            break;
        case Stream::State::Failed:
            exitCode = 1;
            app.quit();
            break;
        case Stream::State::Idle:
            app.quit();
            break;
        default:
            break;
        }
    });

    // Ctrl+C: tear the session down instead of leaving it to time out.
    std::signal(SIGINT, onInterrupt);
    QTimer interruptCheck;
    QObject::connect(&interruptCheck, &QTimer::timeout, &app, [&] {
        if (!interrupted.exchange(false))
            return;
        if (stream.state() == Stream::State::Idle)
            app.quit();
        else
            stream.close();
    });
    interruptCheck.start(100);

    stream.open(*request);
    app.exec();
    std::signal(SIGINT, SIG_DFL);
    report.stop();

    // Whatever arrived before the close.
    const QByteArray rest = stream.readAll();
    if (file.isOpen())
        file.write(rest);
    file.close();

    const StreamStatistics s = stream.statistics();
    QTextStream out(stderr);
    out << QStringLiteral("bytes %1  packets %2  empty %3  lost %4  reordered %5  duplicates %6  late %7  resyncs %8  "
                          "rtcp %9  dropped %10")
               .arg(s.bytes)
               .arg(s.rtp.packets)
               .arg(s.rtp.emptyPackets)
               .arg(s.rtp.lost)
               .arg(s.rtp.reordered)
               .arg(s.rtp.duplicates)
               .arg(s.rtp.late)
               .arg(s.rtp.resyncs)
               .arg(s.rtcpPackets)
               .arg(s.bytesDropped)
        << '\n';
    if (verbose && s.receiveBufferSize)
        out << "receive buffer " << s.receiveBufferSize << " bytes\n";
    if (verbose)
        out << "last signal: " << signalLine(stream.signalStatus()) << '\n';
    return exitCode;
}
