// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/si.h>

#include <QMap>

#include <algorithm>

namespace satip::si {

namespace {

// The sections of one table version, until all of them are in.
struct TableState
{
    int version = -1;     // collecting this version
    int doneVersion = -1; // last version reported
    QMap<int, Section> sections;
};

}

struct Decoder::Private
{
    Callbacks callbacks;
    Options options;
    SectionDemux demux;
    QHash<quint64, TableState> tables;
    QHash<quint64, int> eitVersions;
    QSet<quint16> pmtPids;
    QHash<quint16, QSet<quint16>> aitPids; // by program

    Private(Callbacks c, const Options &o)
        : callbacks(std::move(c)), options(o), demux([this](const Section &s) { onSection(s); })
    {
        addBasePids();
    }

    void addBasePids()
    {
        demux.addPid(Pid::Pat);
        if (options.nit)
            demux.addPid(Pid::Nit);
        demux.addPid(Pid::Sdt);
        if (options.eit)
            demux.addPid(Pid::Eit);
        if (options.time)
            demux.addPid(Pid::Tdt);
    }

    bool wanted(const Section &s) const
    {
        const quint8 t = s.tableId();
        switch (s.pid) {
        case Pid::Pat:
            return t == TableId::Pat;
        case Pid::Nit:
            return t == TableId::NitActual || (t == TableId::NitOther && options.nitOther);
        case Pid::Sdt:
            return t == TableId::SdtActual || (t == TableId::SdtOther && options.sdtOther);
        case Pid::Eit:
            if (t == TableId::EitPfActual)
                return true;
            if (t == TableId::EitPfOther)
                return options.eitOther;
            if (t >= 0x50 && t <= 0x5F)
                return options.eitSchedule;
            if (t >= 0x60 && t <= TableId::EitScheduleLast)
                return options.eitSchedule && options.eitOther;
            return false;
        case Pid::Tdt:
            return t == TableId::Tdt || t == TableId::Tot;
        default:
            return (t == TableId::Pmt && pmtPids.contains(s.pid)) || (t == TableId::Ait && isAitPid(s.pid));
        }
    }

    void onSection(const Section &s)
    {
        if (!wanted(s))
            return;
        if (s.tableId() == TableId::Tdt || s.tableId() == TableId::Tot) {
            if (auto t = parseTime(s); t && callbacks.time)
                callbacks.time(*t);
            return;
        }
        if (!s.longForm() || !s.currentNext())
            return;
        if (s.pid == Pid::Eit) {
            onEit(s);
            return;
        }

        // Table identity: table, extension and, for SDT, the network.
        quint64 key = quint64(s.tableId()) << 48 | quint64(s.tableIdExtension()) << 32 | s.pid;
        if (s.tableId() == TableId::SdtActual || s.tableId() == TableId::SdtOther) {
            if (s.payloadSize() >= 2)
                key |= quint64(quint16(uchar(s.data.at(8)) << 8 | uchar(s.data.at(9)))) << 16;
        }
        TableState &table = tables[key];
        if (s.version() == table.doneVersion)
            return;
        if (s.version() != table.version) {
            table.version = s.version();
            table.sections.clear();
        }
        if (s.sectionNumber() > s.lastSectionNumber())
            return;
        table.sections.insert(s.sectionNumber(), s);
        // Every section of the table carries the same last_section_number.
        if (table.sections.size() != s.lastSectionNumber() + 1)
            return;
        table.doneVersion = table.version;
        const QList<Section> sections = table.sections.values();
        table.sections.clear();
        complete(s.tableId(), sections);
    }

    void complete(quint8 tableId, const QList<Section> &sections)
    {
        switch (tableId) {
        case TableId::Pat: {
            std::optional<Pat> pat;
            for (const Section &s : sections) {
                auto part = parsePat(s);
                if (!part)
                    return;
                if (!pat)
                    pat = part;
                else {
                    pat->programs += part->programs;
                    if (part->nitPid)
                        pat->nitPid = part->nitPid;
                }
            }
            updatePmtPids(*pat);
            if (callbacks.pat)
                callbacks.pat(*pat);
            break;
        }
        case TableId::Pmt:
            // A PMT is one section.
            if (auto pmt = parsePmt(sections.first())) {
                updateAitPids(*pmt);
                if (callbacks.pmt)
                    callbacks.pmt(*pmt);
            }
            break;
        case TableId::Ait: {
            std::optional<Ait> ait;
            for (const Section &s : sections) {
                auto part = parseAit(s);
                if (!part)
                    return;
                if (!ait)
                    ait = part;
                else
                    ait->applications += part->applications;
            }
            if (callbacks.ait)
                callbacks.ait(*ait);
            break;
        }
        case TableId::NitActual:
        case TableId::NitOther: {
            std::optional<Nit> nit;
            for (const Section &s : sections) {
                auto part = parseNit(s);
                if (!part)
                    return;
                if (!nit)
                    nit = part;
                else {
                    nit->descriptors += part->descriptors;
                    nit->transportStreams += part->transportStreams;
                    if (nit->networkName.isEmpty())
                        nit->networkName = part->networkName;
                }
            }
            if (callbacks.nit)
                callbacks.nit(*nit);
            break;
        }
        case TableId::SdtActual:
        case TableId::SdtOther: {
            std::optional<Sdt> sdt;
            for (const Section &s : sections) {
                auto part = parseSdt(s);
                if (!part)
                    return;
                if (!sdt)
                    sdt = part;
                else
                    sdt->services += part->services;
            }
            if (callbacks.sdt)
                callbacks.sdt(*sdt);
            break;
        }
        default:
            break;
        }
    }

    void onEit(const Section &s)
    {
        // EIT sections are reported one by one; schedules are too large to
        // wait for whole tables.
        if (s.payloadSize() < 4)
            return;
        const quint16 tsid = quint16(uchar(s.data.at(8)) << 8 | uchar(s.data.at(9)));
        const quint16 onid = quint16(uchar(s.data.at(10)) << 8 | uchar(s.data.at(11)));
        const quint64 key = quint64(s.tableId()) << 56 | quint64(s.sectionNumber()) << 48
            | quint64(s.tableIdExtension()) << 32 | quint64(tsid) << 16 | onid;
        auto it = eitVersions.find(key);
        if (it != eitVersions.end() && *it == s.version())
            return;
        eitVersions.insert(key, s.version());
        if (auto eit = parseEit(s); eit && callbacks.eit)
            callbacks.eit(*eit);
    }

    void updatePmtPids(const Pat &pat)
    {
        if (!options.pmt)
            return;
        QSet<quint16> next;
        QSet<quint16> programs;
        for (const Pat::Program &program : pat.programs) {
            next.insert(program.pmtPid);
            programs.insert(program.programNumber);
        }
        const QList<quint16> known = aitPids.keys();
        for (quint16 program : known) {
            if (!programs.contains(program))
                setAitPids(program, {});
        }
        for (quint16 pid : std::as_const(pmtPids)) {
            if (!next.contains(pid) && !isBasePid(pid) && !isAitPid(pid))
                demux.removePid(pid);
        }
        for (quint16 pid : std::as_const(next))
            demux.addPid(pid);
        // Forget PMTs of programs that are gone, so they report again if they come back.
        for (auto it = tables.begin(); it != tables.end();) {
            if (quint8(it.key() >> 48) == TableId::Pmt && !next.contains(quint16(it.key())))
                it = tables.erase(it);
            else
                ++it;
        }
        pmtPids = next;
    }

    void updateAitPids(const Pmt &pmt)
    {
        if (!options.ait)
            return;
        QSet<quint16> pids;
        for (const ElementaryStream &es : pmt.streams) {
            if (es.isAit())
                pids.insert(es.pid);
        }
        setAitPids(pmt.programNumber, pids);
    }

    // Programs can share one.
    void setAitPids(quint16 program, const QSet<quint16> &pids)
    {
        const QSet<quint16> old = aitPids.take(program);
        if (!pids.isEmpty())
            aitPids.insert(program, pids);
        for (quint16 pid : pids)
            demux.addPid(pid);
        for (quint16 pid : old) {
            if (isAitPid(pid))
                continue;
            if (!isBasePid(pid) && !pmtPids.contains(pid))
                demux.removePid(pid);
            tables.removeIf([pid](const auto &it) {
                return quint8(it.key() >> 48) == TableId::Ait && quint16(it.key()) == pid;
            });
        }
    }

    bool isAitPid(quint16 pid) const
    {
        return std::any_of(aitPids.begin(), aitPids.end(), [pid](const QSet<quint16> &pids) { return pids.contains(pid); });
    }

    static bool isBasePid(quint16 pid)
    {
        return pid == Pid::Pat || pid == Pid::Nit || pid == Pid::Sdt || pid == Pid::Eit || pid == Pid::Tdt;
    }
};

Decoder::Decoder(Callbacks callbacks) : Decoder(std::move(callbacks), Options{}) {}

Decoder::Decoder(Callbacks callbacks, const Options &options) : d(new Private(std::move(callbacks), options)) {}

Decoder::~Decoder()
{
    delete d;
}

void Decoder::feed(const char *data, qsizetype size)
{
    d->demux.feed(data, size);
}

void Decoder::reset()
{
    for (quint16 pid : std::as_const(d->pmtPids)) {
        if (!Private::isBasePid(pid))
            d->demux.removePid(pid);
    }
    const QList<quint16> programs = d->aitPids.keys();
    for (quint16 program : programs)
        d->setAitPids(program, {});
    d->pmtPids.clear();
    d->tables.clear();
    d->eitVersions.clear();
    d->demux.reset();
}

const SectionDemux &Decoder::demux() const
{
    return d->demux;
}

QList<quint16> Decoder::pids() const
{
    QList<quint16> list{Pid::Pat};
    if (d->options.nit)
        list << Pid::Nit;
    list << Pid::Sdt;
    if (d->options.eit)
        list << Pid::Eit;
    if (d->options.time)
        list << Pid::Tdt;
    QList<quint16> more(d->pmtPids.begin(), d->pmtPids.end());
    for (const QSet<quint16> &pids : std::as_const(d->aitPids))
        more += pids.values();
    std::sort(more.begin(), more.end());
    for (quint16 pid : more) {
        if (!list.contains(pid))
            list << pid;
    }
    return list;
}

}
