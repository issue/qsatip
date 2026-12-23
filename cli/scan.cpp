// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands.h"

#include <satip/discovery.h>
#include <satip/scanner.h>
#include <satip/scantables.h>

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QSet>
#include <QTextStream>
#include <QTimer>

#include <csignal>

using namespace satip;

namespace {

volatile std::sig_atomic_t interrupted = 0;

void onInterrupt(int)
{
    interrupted = 1;
}

QString describe(const ScanService &s)
{
    QString kind = s.kind == ScanService::Kind::Tv ? (s.hd ? QStringLiteral("TV HD") : QStringLiteral("TV"))
                 : s.kind == ScanService::Kind::Radio ? QStringLiteral("radio") : QStringLiteral("data");
    QString line = QStringLiteral("%1  %2  %3").arg(s.lcn ? QString::number(*s.lcn) : QStringLiteral("-"), 4).arg(kind, -6).arg(s.name);
    if (s.scrambled)
        line += QStringLiteral("  (scrambled)");
    return line;
}

}

int runScan(QCoreApplication &app, const QStringList &arguments)
{
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral(
        "Scan a server for services.\n\n"
        "Terrestrial: walks the band plan (UHF, and VHF III with --vhf).\n"
        "Cable: a network scan from --freq, or a band scan without it.\n"
        "Satellite: starts from --position, --table (a dtv-scan-tables file) or --freq/--pol/--sr, then follows the NIT.\n"
        "--detect finds which satellite each input receives.\n"
        "--region takes the start frequencies of a terrestrial or cable region from the tables."));
    parser.addHelpOption();
    parser.addPositionalArgument(QStringLiteral("server"), QStringLiteral("Host, host:port or UUID."));
    const QCommandLineOption systemOption({QStringLiteral("y"), QStringLiteral("system")},
                                          QStringLiteral("dvbt2, dvbt, dvbt+t2, dvbc or dvbs (default dvbt+t2)."),
                                          QStringLiteral("system"), QStringLiteral("dvbt+t2"));
    const QCommandLineOption vhfOption(QStringLiteral("vhf"), QStringLiteral("Include VHF band III."));
    const QCommandLineOption rangeOption(QStringLiteral("range"),
                                         QStringLiteral("Band plan as first-last:step[:bandwidth] in MHz."),
                                         QStringLiteral("range"));
    const QCommandLineOption freqOption({QStringLiteral("f"), QStringLiteral("freq")},
                                        QStringLiteral("Start frequency in MHz (repeatable)."), QStringLiteral("MHz"));
    const QCommandLineOption polOption(QStringLiteral("pol"), QStringLiteral("Satellite polarization h, v, l, r."),
                                       QStringLiteral("pol"), QStringLiteral("h"));
    const QCommandLineOption srOption(QStringLiteral("sr"), QStringLiteral("Symbol rate in kSym/s (repeatable)."),
                                      QStringLiteral("ksym"));
    const QCommandLineOption mtypeOption(QStringLiteral("mtype"), QStringLiteral("Modulation (repeatable): 64qam, 256qam, qpsk, 8psk..."),
                                         QStringLiteral("mtype"));
    const QCommandLineOption srcOption(QStringLiteral("src"), QStringLiteral("Satellite source 1-4."), QStringLiteral("n"),
                                       QStringLiteral("1"));
    const QCommandLineOption tableOption(QStringLiteral("table"), QStringLiteral("dtv-scan-tables file (dvbv5 format)."),
                                         QStringLiteral("file"));
    const QCommandLineOption nitOption(QStringLiteral("nit"), QStringLiteral("Follow the NIT also for terrestrial."));
    const QCommandLineOption noNitOption(QStringLiteral("no-nit"), QStringLiteral("Scan only the given transponders."));
    const QCommandLineOption outOption({QStringLiteral("o"), QStringLiteral("output")},
                                       QStringLiteral("Write the channel list as JSON."), QStringLiteral("file"));
    const QCommandLineOption m3uOption(QStringLiteral("m3u"), QStringLiteral("Write the channel list as M3U."),
                                       QStringLiteral("file"));
    const QCommandLineOption lockOption(QStringLiteral("lock-timeout"), QStringLiteral("Wait for lock this long (ms)."),
                                        QStringLiteral("ms"));
    const QCommandLineOption tablesOption(QStringLiteral("tables-timeout"),
                                          QStringLiteral("Wait for the tables this long after lock (ms)."), QStringLiteral("ms"),
                                          QStringLiteral("8000"));
    const QCommandLineOption tablesDirOption(QStringLiteral("tables-dir"),
                                             QStringLiteral("dtv-scan-tables folder with dvb-s, dvb-t and dvb-c."),
                                             QStringLiteral("dir"), QStringLiteral(SATIP_SCAN_TABLES_DIR));
    const QCommandLineOption detectOption(QStringLiteral("detect"),
                                          QStringLiteral("Detect the satellites on these inputs, e.g. 1-4 or 1,2."),
                                          QStringLiteral("inputs"));
    const QCommandLineOption positionOption(QStringLiteral("position"),
                                            QStringLiteral("Satellite position for the start transponders, e.g. 19.2E."),
                                            QStringLiteral("pos"));
    const QCommandLineOption regionOption(QStringLiteral("region"),
                                          QStringLiteral("Terrestrial or cable region from the tables, e.g. de-Berlin."),
                                          QStringLiteral("name"));
    parser.addOptions({systemOption, vhfOption, rangeOption, freqOption, polOption, srOption, mtypeOption, srcOption,
                       tableOption, nitOption, noNitOption, outOption, m3uOption, lockOption, tablesOption,
                       tablesDirOption, detectOption, positionOption, regionOption});
    parser.process(arguments);

    QTextStream out(stdout);
    QTextStream err(stderr);
    if (parser.positionalArguments().size() != 1) {
        err << parser.helpText();
        return 2;
    }

    Scanner::Options options;
    QString server = parser.positionalArguments().first();
    if (server.count(u'-') == 4 && server.size() == 36) {
        Discovery discovery;
        discovery.start();
        waitUntil([&] { return discovery.server(server).has_value(); }, 4000);
        const auto info = discovery.server(server);
        if (!info) {
            err << "Server " << server << " not found\n";
            return 1;
        }
        options.host = info->host();
    } else {
        const int colon = server.lastIndexOf(u':');
        if (colon > 0 && server.count(u':') == 1) {
            options.rtspPort = quint16(server.mid(colon + 1).toUInt());
            server.truncate(colon);
        }
        options.host = server;
    }
    if (parser.isSet(lockOption))
        options.lockTimeoutMs = parser.value(lockOption).toInt();
    options.tablesTimeoutMs = parser.value(tablesOption).toInt();
    if (parser.isSet(nitOption))
        options.followNit = true;
    if (parser.isSet(noNitOption))
        options.followNit = false;

    const QString system = parser.value(systemOption).toLower();
    const int src = parser.value(srcOption).toInt();
    QList<double> freqs;
    for (const QString &f : parser.values(freqOption))
        freqs << f.toDouble();
    QList<int> symbolRates;
    for (const QString &s : parser.values(srOption))
        symbolRates << s.toInt();
    QList<Modulation> modulations;
    for (const QString &m : parser.values(mtypeOption)) {
        const auto v = parseModulation(m.toLower());
        if (!v) {
            err << "Unknown modulation " << m << '\n';
            return 2;
        }
        modulations << *v;
    }

    BandPlan plan;
    if (parser.isSet(rangeOption)) {
        const QStringList parts = parser.value(rangeOption).split(u':');
        const QStringList bounds = parts.value(0).split(u'-');
        if (parts.size() < 2 || bounds.size() != 2) {
            err << "--range wants first-last:step[:bandwidth]\n";
            return 2;
        }
        plan = BandPlan::range(bounds[0].toDouble(), bounds[1].toDouble(), parts[1].toDouble(),
                               parts.value(2, parts[1]).toDouble());
    }

    const ScanTables tables({parser.value(tablesDirOption)});
    const bool detect = parser.isSet(detectOption);
    QList<ScanTarget> targets;
    if (detect) {
        QList<int> inputs;
        for (const QString &part : parser.value(detectOption).split(u',', Qt::SkipEmptyParts)) {
            const QStringList range = part.split(u'-');
            for (int i = range.value(0).toInt(); i <= range.value(range.size() - 1).toInt(); ++i)
                inputs << i;
        }
        QList<int> positions = commonSatellitePositions();
        if (parser.isSet(positionOption)) {
            const auto p = ScanTables::orbitalFromName(parser.value(positionOption).toUpper());
            if (!p) {
                err << "Unknown position " << parser.value(positionOption) << '\n';
                return 2;
            }
            positions = {*p};
        }
        targets = satelliteDetectionTargets(tables, inputs, positions);
        options.followNit = false;
    } else if (parser.isSet(positionOption)) {
        const auto p = ScanTables::orbitalFromName(parser.value(positionOption).toUpper());
        if (!p) {
            err << "Unknown position " << parser.value(positionOption) << '\n';
            return 2;
        }
        targets = tableTargets(tables.satelliteEntries(*p, src));
    } else if (parser.isSet(regionOption)) {
        const QString folder = system == u"dvbc" ? QStringLiteral("dvb-c") : QStringLiteral("dvb-t");
        targets = tableTargets(tables.entries(folder, parser.value(regionOption)));
        if (targets.isEmpty()) {
            err << "No region " << parser.value(regionOption) << " in " << folder << '\n';
            return 2;
        }
    } else if (parser.isSet(tableOption)) {
        QFile file(parser.value(tableOption));
        if (!file.open(QIODevice::ReadOnly)) {
            err << "Cannot open " << file.fileName() << ": " << file.errorString() << '\n';
            return 1;
        }
        QStringList warnings;
        const auto entries = parseDvbv5(file.readAll(), src, &warnings);
        for (const QString &w : warnings)
            err << w << '\n';
        targets << tableTargets(entries);
    } else if (system == u"dvbt" || system == u"dvbt2" || system == u"dvbt+t2") {
        if (plan.channels.isEmpty()) {
            if (!freqs.isEmpty()) {
                for (double f : freqs)
                    plan.channels << BandPlan::Channel{f, 8};
            } else {
                plan = BandPlan::europe(parser.isSet(vhfOption));
            }
        }
        targets = terrestrialTargets(plan, system != u"dvbt", system != u"dvbt2");
    } else if (system == u"dvbc") {
        if (symbolRates.isEmpty())
            symbolRates = {6900, 6875, 6111};
        if (modulations.isEmpty())
            modulations = {Modulation::Qam256, Modulation::Qam64};
        if (plan.channels.isEmpty()) {
            if (!freqs.isEmpty()) {
                for (double f : freqs)
                    plan.channels << BandPlan::Channel{f, 8};
            } else {
                plan = BandPlan::range(114, 858, 8, 8);
            }
        }
        targets = cableTargets(plan, symbolRates, modulations);
    } else if (system == u"dvbs" || system == u"dvbs2") {
        const auto pol = parsePolarization(parser.value(polOption).toLower());
        if (freqs.isEmpty() || symbolRates.isEmpty() || !pol) {
            err << "A satellite scan needs --table, or --freq, --pol and --sr\n";
            return 2;
        }
        for (double f : freqs) {
            ScanTarget t;
            for (int sr : symbolRates) {
                TuneRequest r;
                r.src = src;
                r.freq = f;
                r.pol = *pol;
                r.sr = sr;
                r.msys = DeliverySystem::DvbS2;
                r.mtype = modulations.value(0, Modulation::Psk8);
                r.ro = RollOff::R035;
                r.plts = false;
                t.variants << r;
                r.msys = DeliverySystem::DvbS;
                r.mtype.reset();
                r.ro.reset();
                r.plts.reset();
                t.variants << r;
            }
            targets << t;
        }
    } else {
        err << "Unknown system " << system << '\n';
        return 2;
    }
    if (targets.isEmpty()) {
        err << "Nothing to scan\n";
        return 1;
    }

    Scanner scanner(options);
    int exitCode = 0;
    bool finished = false;
    QString current;
    QObject::connect(&scanner, &Scanner::tuning, &app, [&](const TuneRequest &r) { current = r.toQuery(); });
    QObject::connect(&scanner, &Scanner::progress, &app, [&](int done, int total) {
        err << QStringLiteral("[%1/%2] %3").arg(done, 3).arg(total).arg(current) << '\n';
        err.flush();
    });
    QObject::connect(&scanner, &Scanner::transponderFound, &app, [&](const ScanTransponder &t) {
        out << "Found tsid " << t.transportStreamId << " onid " << t.originalNetworkId
            << (t.networkName.isEmpty() ? QString() : QStringLiteral(" \"%1\"").arg(t.networkName)) << " on "
            << t.tune.toQuery() << '\n';
        out.flush();
    });
    QObject::connect(&scanner, &Scanner::serviceFound, &app, [&](const ScanService &s) {
        out << "    " << describe(s) << '\n';
        out.flush();
    });
    QObject::connect(&scanner, &Scanner::failed, &app, [&](const Error &e) {
        err << "Scan failed: " << e.message << '\n';
        exitCode = 1;
    });
    QObject::connect(&scanner, &Scanner::finished, &app, [&](bool) { finished = true; });

    std::signal(SIGINT, onInterrupt);
    std::signal(SIGTERM, onInterrupt);
    QTimer interruptCheck;
    QObject::connect(&interruptCheck, &QTimer::timeout, &app, [&] {
        if (interrupted && scanner.isRunning()) {
            err << "Cancelled\n";
            scanner.cancel();
        }
    });
    interruptCheck.start(200);

    err << "Scanning " << targets.size() << " targets on " << options.host << '\n';
    scanner.start(targets);
    waitUntil([&] { return finished; });
    waitUntil([] { return false; }, 1500); // let the TEARDOWN go out

    const ChannelList list = scanner.result();
    if (detect) {
        QHash<int, int> found;
        for (const ScanTransponder &t : list.transponders) {
            if (t.orbitalPosition)
                found.insert(t.tune.src.value_or(1), *t.orbitalPosition);
        }
        out << "\n";
        QSet<int> inputs;
        for (const ScanTarget &t : std::as_const(targets))
            inputs.insert(t.variants.value(0).src.value_or(1));
        QList<int> sorted(inputs.cbegin(), inputs.cend());
        std::sort(sorted.begin(), sorted.end());
        for (int i : sorted)
            out << "Input " << i << ": " << (found.contains(i) ? ScanTables::positionName(found.value(i)) : QStringLiteral("nothing found")) << '\n';
        return exitCode;
    }
    out << "\n" << list.transponders.size() << " transponders, " << list.services.size() << " services\n";
    for (const ScanService &s : list.services)
        out << "  " << describe(s) << '\n';

    if (parser.isSet(outOption)) {
        QFile f(parser.value(outOption));
        if (!f.open(QIODevice::WriteOnly) || f.write(list.toJson()) < 0) {
            err << "Cannot write " << f.fileName() << '\n';
            exitCode = 1;
        }
    }
    if (parser.isSet(m3uOption)) {
        QFile f(parser.value(m3uOption));
        if (!f.open(QIODevice::WriteOnly)
            || f.write(list.toM3u(options.host, options.rtspPort)) < 0) {
            err << "Cannot write " << f.fileName() << '\n';
            exitCode = 1;
        }
    }
    return exitCode;
}
