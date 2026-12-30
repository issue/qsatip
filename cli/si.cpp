// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands.h"

#include <satip/si.h>

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFile>
#include <QMap>
#include <QTextStream>

using namespace satip;

namespace {

QString hex(quint32 v, int width = 4)
{
    return QStringLiteral("0x%1").arg(v, width, 16, QLatin1Char('0'));
}

QString describe(const si::Delivery &delivery)
{
    if (const auto *s = std::get_if<si::SatelliteDelivery>(&delivery)) {
        return QStringLiteral("satellite %1 %2%3  ")
                   .arg(qAbs(s->orbitalPosition) / 10.0)
                   .arg(QChar(s->orbitalPosition < 0 ? u'W' : u'E'))
                   .arg(QString())
            + si::toTuneRequest(*s).toQuery();
    }
    if (const auto *c = std::get_if<si::CableDelivery>(&delivery))
        return QStringLiteral("cable  ") + si::toTuneRequest(*c).toQuery();
    if (const auto *t = std::get_if<si::TerrestrialDelivery>(&delivery))
        return QStringLiteral("terrestrial  ") + si::toTuneRequest(*t).toQuery();
    if (const auto *t2 = std::get_if<si::T2Delivery>(&delivery)) {
        QStringList freqs;
        for (quint32 f : t2->centreFrequenciesHz)
            freqs << QString::number(f / 1e6);
        return QStringLiteral("DVB-T2 plp %1 t2id %2 %3 MHz").arg(t2->plpId).arg(t2->t2SystemId).arg(freqs.join(u','));
    }
    return QStringLiteral("no delivery descriptor");
}

QString kindName(si::ElementaryStream::Kind kind)
{
    switch (kind) {
    case si::ElementaryStream::Kind::Video: return QStringLiteral("video");
    case si::ElementaryStream::Kind::Audio: return QStringLiteral("audio");
    case si::ElementaryStream::Kind::Subtitles: return QStringLiteral("subtitles");
    case si::ElementaryStream::Kind::Teletext: return QStringLiteral("teletext");
    case si::ElementaryStream::Kind::Data: return QStringLiteral("data");
    case si::ElementaryStream::Kind::Other: break;
    }
    return QStringLiteral("other");
}

QString controlName(quint8 control)
{
    switch (control) {
    case si::Application::AutoStart: return QStringLiteral("autostart");
    case si::Application::Present: return QStringLiteral("present");
    case si::Application::Destroy: return QStringLiteral("destroy");
    case si::Application::Kill: return QStringLiteral("kill");
    case si::Application::Disabled: return QStringLiteral("disabled");
    }
    return QStringLiteral("control %1").arg(control);
}

}

int runSi(QCoreApplication &app, const QStringList &arguments)
{
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Show the PSI/SI tables of a recorded transport stream."));
    parser.addHelpOption();
    parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("A .ts file, or - for standard input."));
    QCommandLineOption eitOption({QStringLiteral("e"), QStringLiteral("eit")},
                                 QStringLiteral("Show events: pf for now and next, all for the schedule too."),
                                 QStringLiteral("pf|all"));
    QCommandLineOption otherOption(QStringLiteral("other"), QStringLiteral("Include NIT, SDT and EIT of other transport streams."));
    parser.addOptions({eitOption, otherOption});
    parser.process(arguments);
    Q_UNUSED(app);

    QTextStream out(stdout);
    QTextStream err(stderr);
    if (parser.positionalArguments().size() != 1) {
        err << parser.helpText();
        return 2;
    }
    QFile file(parser.positionalArguments().first());
    const bool opened = file.fileName() == u"-" ? file.open(stdin, QIODevice::ReadOnly) : file.open(QIODevice::ReadOnly);
    if (!opened) {
        err << "Cannot open " << file.fileName() << ": " << file.errorString() << "\n";
        return 1;
    }

    const QString eitMode = parser.value(eitOption);
    si::Decoder::Options options;
    options.eit = !eitMode.isEmpty();
    options.ait = true;
    options.eitSchedule = eitMode == u"all";
    options.eitOther = options.nitOther = options.sdtOther = parser.isSet(otherOption);

    QMap<quint16, si::Pmt> pmts;
    QMultiMap<quint16, si::Ait> aits; // by PID
    QHash<quint16, QString> names;
    QMap<QString, si::Event> events; // sorted by service, then start
    si::Decoder::Callbacks callbacks;
    callbacks.pat = [&](const si::Pat &pat) {
        out << "PAT  tsid " << pat.transportStreamId << "  version " << pat.version << "  programs "
            << pat.programs.size() << "\n";
    };
    callbacks.pmt = [&](const si::Pmt &pmt) { pmts.insert(pmt.programNumber, pmt); };
    callbacks.ait = [&](const si::Ait &ait) {
        for (auto it = aits.find(ait.pid); it != aits.end() && it.key() == ait.pid; ++it) {
            if (it->applicationType == ait.applicationType && it->test == ait.test) {
                *it = ait;
                return;
            }
        }
        aits.insert(ait.pid, ait);
    };
    callbacks.sdt = [&](const si::Sdt &sdt) {
        out << "SDT " << (sdt.actual ? "actual" : "other") << "  tsid " << sdt.transportStreamId << "  onid "
            << sdt.originalNetworkId << "  version " << sdt.version << "\n";
        for (const si::Service &s : sdt.services) {
            if (sdt.actual)
                names.insert(s.serviceId, s.name);
            out << "  " << qSetFieldWidth(6) << s.serviceId << qSetFieldWidth(0) << "  type " << hex(s.serviceType, 2)
                << (s.freeCaMode ? "  scrambled" : "") << "  \"" << s.name << "\"  (" << s.providerName << ")\n";
        }
    };
    callbacks.nit = [&](const si::Nit &nit) {
        out << "NIT " << (nit.actual ? "actual" : "other") << "  network " << nit.networkId << " \"" << nit.networkName
            << "\"  version " << nit.version << "\n";
        for (const si::TransportStream &ts : nit.transportStreams) {
            out << "  tsid " << ts.transportStreamId << "  onid " << ts.originalNetworkId << "  " << describe(ts.delivery)
                << "  services " << ts.services.size() << "\n";
            if (!ts.logicalChannels.isEmpty()) {
                QStringList lcns;
                for (const auto &l : ts.logicalChannels)
                    lcns << QStringLiteral("%1=%2%3").arg(l.serviceId).arg(l.number).arg(l.visible ? "" : "(hidden)");
                out << "    LCN " << lcns.join(u' ') << "\n";
            }
        }
    };
    callbacks.eit = [&](const si::Eit &eit) {
        for (const si::Event &e : eit.events) {
            const QString key = QStringLiteral("%1 %2 %3")
                                    .arg(eit.serviceId, 5, 10, QLatin1Char('0'))
                                    .arg(e.start.toString(Qt::ISODate))
                                    .arg(e.eventId);
            events.insert(key, e);
        }
    };
    bool timeShown = false;
    callbacks.time = [&](const si::TimeInfo &t) {
        if (timeShown && !t.fromTot)
            return;
        timeShown = true;
        out << (t.fromTot ? "TOT  " : "TDT  ") << t.utc.toString(Qt::ISODate);
        for (const si::TimeOffset &o : t.offsets)
            out << "  " << o.country << (o.offsetMinutes >= 0 ? " +" : " ") << o.offsetMinutes << " min";
        out << "\n";
    };

    si::Decoder decoder(callbacks, options);
    QByteArray chunk;
    while (!(chunk = file.read(1 << 20)).isEmpty())
        decoder.feed(chunk);

    for (const si::Pmt &pmt : std::as_const(pmts)) {
        out << "PMT  program " << pmt.programNumber << "  PCR " << pmt.pcrPid << (pmt.scrambled ? "  scrambled" : "")
            << "\n";
        for (const si::ElementaryStream &es : pmt.streams) {
            out << "  pid " << qSetFieldWidth(5) << es.pid << qSetFieldWidth(0) << "  " << hex(es.streamType, 2) << "  "
                << kindName(es.kind) << " " << es.codec << (es.language.isEmpty() ? "" : " ") << es.language
                << (es.audioType == 3 ? " (audio description)" : "") << "\n";
        }
    }
    for (const si::Pmt &pmt : std::as_const(pmts)) {
        for (const si::ElementaryStream &es : pmt.streams) {
            if (!es.isAit())
                continue;
            const QList<si::Ait> tables = aits.values(es.pid);
            for (const si::Ait &ait : tables) {
                out << "AIT  program " << pmt.programNumber << " \"" << names.value(pmt.programNumber) << "\""
                    << (ait.applicationType == si::Ait::HbbTv ? QString() : QStringLiteral("  type ") + hex(ait.applicationType))
                    << (ait.test ? "  test" : "") << "\n";
                for (const si::Application &page : ait.applications) {
                    out << "  " << controlName(page.control) << "  " << hex(page.organisationId) << "/"
                        << hex(page.applicationId) << "  \"" << page.name << "\"  "
                        << (page.url.isEmpty() ? QStringLiteral("no address") : page.url) << "\n";
                }
            }
        }
    }
    if (!events.isEmpty()) {
        out << "Events\n";
        for (const si::Event &e : std::as_const(events)) {
            out << "  " << e.start.toLocalTime().toString(QStringLiteral("ddd HH:mm")) << " "
                << qSetFieldWidth(4) << e.durationSeconds / 60 << qSetFieldWidth(0) << " min  " << e.name;
            if (e.minimumAge)
                out << "  (" << e.minimumAge << "+)";
            out << "\n";
            if (!e.shortText.isEmpty())
                out << "      " << e.shortText.left(100).replace(u'\n', u' ') << "\n";
        }
    }
    const auto &demux = decoder.demux();
    out << "CRC errors " << demux.crcErrors() << "  continuity errors " << demux.continuityErrors() << "\n";
    return 0;
}
