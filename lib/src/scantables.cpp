// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/scantables.h>

#include <QDir>
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace satip {

namespace {

std::optional<Fec> fecValue(const QString &v)
{
    static const QHash<QString, Fec> map{
        {QStringLiteral("1/2"), Fec::F12}, {QStringLiteral("2/3"), Fec::F23}, {QStringLiteral("3/4"), Fec::F34},
        {QStringLiteral("5/6"), Fec::F56}, {QStringLiteral("7/8"), Fec::F78}, {QStringLiteral("8/9"), Fec::F89},
        {QStringLiteral("3/5"), Fec::F35}, {QStringLiteral("4/5"), Fec::F45}, {QStringLiteral("9/10"), Fec::F910},
    };
    const auto it = map.constFind(v);
    return it == map.constEnd() ? std::nullopt : std::optional<Fec>(*it);
}

std::optional<Modulation> modulationValue(const QString &v)
{
    static const QHash<QString, Modulation> map{
        {QStringLiteral("QPSK"), Modulation::Qpsk},     {QStringLiteral("PSK/8"), Modulation::Psk8},
        {QStringLiteral("8PSK"), Modulation::Psk8},     {QStringLiteral("QAM/16"), Modulation::Qam16},
        {QStringLiteral("QAM/32"), Modulation::Qam32},  {QStringLiteral("QAM/64"), Modulation::Qam64},
        {QStringLiteral("QAM/128"), Modulation::Qam128}, {QStringLiteral("QAM/256"), Modulation::Qam256},
    };
    const auto it = map.constFind(v);
    return it == map.constEnd() ? std::nullopt : std::optional<Modulation>(*it);
}

std::optional<GuardInterval> guardValue(const QString &v)
{
    static const QHash<QString, GuardInterval> map{
        {QStringLiteral("1/4"), GuardInterval::G1_4},       {QStringLiteral("1/8"), GuardInterval::G1_8},
        {QStringLiteral("1/16"), GuardInterval::G1_16},     {QStringLiteral("1/32"), GuardInterval::G1_32},
        {QStringLiteral("1/128"), GuardInterval::G1_128},   {QStringLiteral("19/128"), GuardInterval::G19_128},
        {QStringLiteral("19/256"), GuardInterval::G19_256},
    };
    const auto it = map.constFind(v);
    return it == map.constEnd() ? std::nullopt : std::optional<GuardInterval>(*it);
}

std::optional<TransmissionMode> modeValue(const QString &v)
{
    static const QHash<QString, TransmissionMode> map{
        {QStringLiteral("1K"), TransmissionMode::T1k},   {QStringLiteral("2K"), TransmissionMode::T2k},
        {QStringLiteral("4K"), TransmissionMode::T4k},   {QStringLiteral("8K"), TransmissionMode::T8k},
        {QStringLiteral("16K"), TransmissionMode::T16k}, {QStringLiteral("32K"), TransmissionMode::T32k},
    };
    const auto it = map.constFind(v);
    return it == map.constEnd() ? std::nullopt : std::optional<TransmissionMode>(*it);
}

std::optional<ScanTableEntry> makeEntry(const QString &name, const QHash<QString, QString> &kv, int src,
                                        QString *problem)
{
    const QString system = kv.value(QStringLiteral("DELIVERY_SYSTEM"));
    const double frequency = kv.value(QStringLiteral("FREQUENCY")).toDouble();
    if (frequency <= 0) {
        *problem = QStringLiteral("no frequency");
        return std::nullopt;
    }
    ScanTableEntry e;
    e.name = name;
    TuneRequest &r = e.tune;
    const auto fec = fecValue(kv.value(QStringLiteral("INNER_FEC")));
    const auto modulation = modulationValue(kv.value(QStringLiteral("MODULATION")));
    const int symbolRate = kv.value(QStringLiteral("SYMBOL_RATE")).toInt();

    if (system == u"DVBS" || system == u"DVBS2") {
        r.src = src;
        r.freq = frequency / 1000.0; // kHz
        r.msys = system == u"DVBS2" ? DeliverySystem::DvbS2 : DeliverySystem::DvbS;
        const QString pol = kv.value(QStringLiteral("POLARIZATION"));
        if (pol == u"HORIZONTAL")
            r.pol = Polarization::Horizontal;
        else if (pol == u"VERTICAL")
            r.pol = Polarization::Vertical;
        else if (pol == u"LEFT")
            r.pol = Polarization::CircularLeft;
        else if (pol == u"RIGHT")
            r.pol = Polarization::CircularRight;
        else {
            *problem = QStringLiteral("no polarization");
            return std::nullopt;
        }
        r.sr = symbolRate / 1000;
        r.fec = fec;
        if (r.msys == DeliverySystem::DvbS2) {
            const QString ro = kv.value(QStringLiteral("ROLLOFF"));
            r.ro = ro == u"25" ? RollOff::R025 : ro == u"20" ? RollOff::R020 : RollOff::R035;
            r.mtype = modulation.value_or(Modulation::Qpsk);
            r.plts = kv.value(QStringLiteral("PILOT")) == u"ON";
            const int streamId = kv.value(QStringLiteral("STREAM_ID"), QStringLiteral("-1")).toInt();
            if (streamId > 0) {
                // SAT>IP 1.2 has no multistream parameter.
                *problem = QStringLiteral("multistream");
                return std::nullopt;
            }
        }
        return e;
    }
    if (system == u"DVBC/ANNEX_A" || system == u"DVBC/ANNEX_C" || system == u"DVBC") {
        r.freq = frequency / 1e6;
        r.msys = DeliverySystem::DvbC;
        r.sr = symbolRate / 1000;
        r.mtype = modulation;
        return e;
    }
    if (system == u"DVBT" || system == u"DVBT2") {
        r.freq = frequency / 1e6;
        r.msys = system == u"DVBT2" ? DeliverySystem::DvbT2 : DeliverySystem::DvbT;
        const double bw = kv.value(QStringLiteral("BANDWIDTH_HZ")).toDouble();
        r.bw = bw > 0 ? bw / 1e6 : 8;
        r.tmode = modeValue(kv.value(QStringLiteral("TRANSMISSION_MODE")));
        r.gi = guardValue(kv.value(QStringLiteral("GUARD_INTERVAL")));
        r.mtype = modulation;
        if (r.msys == DeliverySystem::DvbT2)
            r.plp = qMax(0, kv.value(QStringLiteral("STREAM_ID"), QStringLiteral("0")).toInt());
        else
            r.fec = fecValue(kv.value(QStringLiteral("CODE_RATE_HP")));
        return e;
    }
    *problem = QStringLiteral("delivery system %1").arg(system.isEmpty() ? QStringLiteral("missing") : system);
    return std::nullopt;
}

}

QList<ScanTableEntry> parseDvbv5(const QByteArray &data, int src, QStringList *warnings)
{
    QList<ScanTableEntry> entries;
    QString name;
    QHash<QString, QString> kv;
    bool inSection = false;

    auto flush = [&] {
        if (!inSection)
            return;
        QString problem;
        if (auto e = makeEntry(name, kv, src, &problem))
            entries << *e;
        else if (warnings)
            warnings->append(QStringLiteral("[%1] skipped: %2").arg(name, problem));
        kv.clear();
    };

    const QList<QByteArray> lines = data.split('\n');
    for (const QByteArray &raw : lines) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.isEmpty() || line.startsWith(u'#'))
            continue;
        if (line.startsWith(u'[') && line.endsWith(u']')) {
            flush();
            name = line.mid(1, line.size() - 2).trimmed();
            inSection = true;
            continue;
        }
        const int eq = line.indexOf(u'=');
        if (eq > 0 && inSection)
            kv.insert(line.left(eq).trimmed().toUpper(), line.mid(eq + 1).trimmed().toUpper());
    }
    flush();
    return entries;
}

ScanTables::ScanTables(const QStringList &roots) : m_roots(roots) {}

bool ScanTables::isEmpty() const
{
    for (const QString &root : m_roots) {
        if (QDir(root + QStringLiteral("/dvb-s")).exists() || QDir(root + QStringLiteral("/dvb-t")).exists())
            return false;
    }
    return true;
}

std::optional<int> ScanTables::orbitalFromName(QStringView name)
{
    static const QRegularExpression re(QStringLiteral("(\\d{1,3})\\.(\\d)([EW])$"));
    const auto m = re.matchView(name);
    if (!m.hasMatch())
        return std::nullopt;
    const int tenths = m.capturedView(1).toInt() * 10 + m.capturedView(2).toInt();
    return m.capturedView(3) == u"W" ? -tenths : tenths;
}

QString ScanTables::positionName(int orbital)
{
    return QStringLiteral("%1.%2°%3").arg(std::abs(orbital) / 10).arg(std::abs(orbital) % 10).arg(QChar(orbital < 0 ? u'W' : u'E'));
}

QString ScanTables::path(const QString &folder, const QString &file) const
{
    for (const QString &root : m_roots) {
        const QString p = root + u'/' + folder + u'/' + file;
        if (QFile::exists(p))
            return p;
    }
    return {};
}

QStringList ScanTables::regions(const QString &folder) const
{
    QSet<QString> names;
    for (const QString &root : m_roots) {
        const QStringList files = QDir(root + u'/' + folder).entryList(QDir::Files);
        for (const QString &f : files)
            names.insert(f);
    }
    QStringList list(names.cbegin(), names.cend());
    std::sort(list.begin(), list.end(), [](const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    return list;
}

QList<ScanTableEntry> ScanTables::entries(const QString &folder, const QString &file, int src) const
{
    QFile f(path(folder, file));
    if (file.isEmpty() || !f.open(QIODevice::ReadOnly))
        return {};
    return parseDvbv5(f.readAll(), src);
}

QList<SatellitePosition> ScanTables::satellites() const
{
    QMap<int, QStringList> byPosition;
    for (const QString &file : regions(QStringLiteral("dvb-s"))) {
        if (const auto orbital = orbitalFromName(file))
            byPosition[*orbital] << file;
    }
    QList<SatellitePosition> list;
    for (auto it = byPosition.cbegin(); it != byPosition.cend(); ++it)
        list.prepend(SatellitePosition{it.key(), it.value()});
    return list;
}

QList<ScanTableEntry> ScanTables::satelliteEntries(int orbital, int src) const
{
    QList<ScanTableEntry> list;
    QSet<QString> seen;
    for (const QString &file : regions(QStringLiteral("dvb-s"))) {
        if (orbitalFromName(file) != orbital)
            continue;
        for (const ScanTableEntry &e : entries(QStringLiteral("dvb-s"), file, src)) {
            // The same transponder in two files, within a MHz.
            const QString key = QStringLiteral("%1%2").arg(qRound(e.tune.freq.value_or(0))).arg(e.tune.pol ? int(*e.tune.pol) : -1);
            if (seen.contains(key))
                continue;
            seen.insert(key);
            list << e;
        }
    }
    std::sort(list.begin(), list.end(), [](const ScanTableEntry &a, const ScanTableEntry &b) {
        return a.tune.freq.value_or(0) < b.tune.freq.value_or(0);
    });
    return list;
}

}
