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
    parser.addPositionalArgument(QStringLiteral("server"), QStringLiteral("Host, host:port of RTSP, or a UUID."));
    parser.addPositionalArgument(QStringLiteral("query"),
                                 QStringLiteral("Tuning query, e.g. \"freq=538&msys=dvbt2&bw=8&pids=0,16,17\"."));
    const QCommandLineOption output({QStringLiteral("o"), QStringLiteral("output")},
                                    QStringLiteral("Write the TS here; - for stdout."), QStringLiteral("file"));
    const QCommandLineOption seconds({QStringLiteral("s"), QStringLiteral("seconds")},
                                     QStringLiteral("How long to record (default 10)."), QStringLiteral("n"),
                                     QStringLiteral("10"));
    const QCommandLineOption retune(QStringLiteral("retune"),
                                    QStringLiteral("Switch to this query halfway through, in the same session."),
                                    QStringLiteral("query"));
    const QCommandLineOption port(QStringLiteral("rtsp-port"), QStringLiteral("RTSP port (default 554)."),
                                  QStringLiteral("port"), QStringLiteral("554"));
    const QCommandLineOption clientPort(QStringLiteral("client-port"),
                                        QStringLiteral("First even UDP port to receive RTP on."),
                                        QStringLiteral("port"), QStringLiteral("0"));
    const QCommandLineOption quiet({QStringLiteral("q"), QStringLiteral("quiet")},
                                   QStringLiteral("Print only the totals."));
    parser.addOptions({output, seconds, retune, port, clientPort, quiet});
    parser.process(arguments);

    const QStringList args = parser.positionalArguments();
    if (args.size() != 2) {
        err() << "Need a server and a query. See --help.\n";
        return 2;
    }

    bool ok = false;
    const double duration = parser.value(seconds).toDouble(&ok);
    if (!ok || duration <= 0) {
        err() << "Bad --seconds value\n";
        return 2;
    }

    QString parseError;
    const auto request = TuneRequest::fromQuery(args[1], &parseError);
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

    Stream::Options options;
    options.rtspPort = quint16(parser.value(port).toUInt());
    options.clientPort = quint16(parser.value(clientPort).toUInt());

    QString server = args[0];
    if (looksLikeUuid(server)) {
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
    }
    const int colon = server.lastIndexOf(u':');
    if (colon > 0 && !server.startsWith(u'[') && server.count(u':') == 1) {
        options.rtspPort = quint16(server.mid(colon + 1).toUInt());
        server.truncate(colon);
    }
    options.host = server;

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
                err() << "Playing stream " << stream.streamId().value_or(-1) << ", session " << stream.sessionId()
                      << ", " << stream.transportDescription() << '\n';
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
