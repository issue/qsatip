// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/tunerequest.h>

#include <QSet>
#include <QUrl>

#include <algorithm>

namespace satip {

namespace {

const char *const kDeliverySystems[] = {"dvbs", "dvbs2", "dvbt", "dvbt2", "dvbc", "dvbc2"};
const char *const kPolarizations[] = {"h", "v", "l", "r"};
const char *const kRollOffs[] = {"0.35", "0.25", "0.20"};
const char *const kModulations[] = {"qpsk", "8psk", "16qam", "32qam", "64qam", "128qam", "256qam"};
const char *const kFecs[] = {"12", "23", "34", "56", "78", "89", "35", "45", "910"};
const char *const kTransmissionModes[] = {"1k", "2k", "4k", "8k", "16k", "32k"};
const char *const kGuardIntervals[] = {"14", "18", "116", "132", "1128", "19128", "19256"};

template <typename E, size_t N>
std::optional<E> parseName(QStringView s, const char *const (&names)[N])
{
    s = s.trimmed();
    for (size_t i = 0; i < N; ++i) {
        if (s.compare(QLatin1String(names[i]), Qt::CaseInsensitive) == 0)
            return static_cast<E>(i);
    }
    return std::nullopt;
}

template <typename E, size_t N>
QString nameOf(E v, const char *const (&names)[N])
{
    return QString::fromLatin1(names[static_cast<size_t>(v)]);
}

std::optional<int> parseInt(QStringView s, int min, int max)
{
    bool ok = false;
    const int v = s.trimmed().toInt(&ok);
    if (!ok || v < min || v > max)
        return std::nullopt;
    return v;
}

std::optional<double> parsePositive(QStringView s)
{
    bool ok = false;
    const double v = s.trimmed().toDouble(&ok);
    if (!ok || !(v > 0))
        return std::nullopt;
    return v;
}

std::optional<bool> parseOnOff(QStringView s)
{
    s = s.trimmed();
    if (s.compare(u"on", Qt::CaseInsensitive) == 0)
        return true;
    if (s.compare(u"off", Qt::CaseInsensitive) == 0)
        return false;
    return std::nullopt;
}

std::optional<bool> parseZeroOne(QStringView s)
{
    s = s.trimmed();
    if (s == u"1")
        return true;
    if (s == u"0")
        return false;
    return std::nullopt;
}

std::optional<QList<quint16>> parsePidCsv(QStringView s)
{
    QList<quint16> pids;
    for (QStringView part : s.split(u',', Qt::SkipEmptyParts)) {
        const auto pid = parseInt(part, 0, 8191);
        if (!pid)
            return std::nullopt;
        pids.append(static_cast<quint16>(*pid));
    }
    if (pids.isEmpty())
        return std::nullopt;
    return pids;
}

QString pidCsv(const QList<quint16> &pids)
{
    QStringList parts;
    parts.reserve(pids.size());
    for (quint16 pid : pids)
        parts.append(QString::number(pid));
    return parts.join(u',');
}

// Sets out from a parsed value; false when the value did not parse.
template <typename T>
bool assign(std::optional<T> &out, std::optional<T> parsed)
{
    if (!parsed)
        return false;
    out = parsed;
    return true;
}

}

QString toQueryValue(DeliverySystem v) { return nameOf(v, kDeliverySystems); }
QString toQueryValue(Polarization v) { return nameOf(v, kPolarizations); }
QString toQueryValue(RollOff v) { return nameOf(v, kRollOffs); }
QString toQueryValue(Modulation v) { return nameOf(v, kModulations); }
QString toQueryValue(Fec v) { return nameOf(v, kFecs); }
QString toQueryValue(TransmissionMode v) { return nameOf(v, kTransmissionModes); }
QString toQueryValue(GuardInterval v) { return nameOf(v, kGuardIntervals); }

std::optional<DeliverySystem> parseDeliverySystem(QStringView s) { return parseName<DeliverySystem>(s, kDeliverySystems); }
std::optional<Polarization> parsePolarization(QStringView s) { return parseName<Polarization>(s, kPolarizations); }
std::optional<Modulation> parseModulation(QStringView s) { return parseName<Modulation>(s, kModulations); }
std::optional<Fec> parseFec(QStringView s) { return parseName<Fec>(s, kFecs); }
std::optional<TransmissionMode> parseTransmissionMode(QStringView s) { return parseName<TransmissionMode>(s, kTransmissionModes); }
std::optional<GuardInterval> parseGuardInterval(QStringView s) { return parseName<GuardInterval>(s, kGuardIntervals); }

std::optional<RollOff> parseRollOff(QStringView s)
{
    // Accept "0.2" as well as "0.20", and "25" as the spec's SDP example has it.
    bool ok = false;
    double v = s.trimmed().toDouble(&ok);
    if (!ok)
        return std::nullopt;
    if (v >= 1)
        v /= 100;
    if (qFuzzyCompare(v, 0.35))
        return RollOff::R035;
    if (qFuzzyCompare(v, 0.25))
        return RollOff::R025;
    if (qFuzzyCompare(v, 0.20))
        return RollOff::R020;
    return std::nullopt;
}

bool isSatellite(DeliverySystem s) { return s == DeliverySystem::DvbS || s == DeliverySystem::DvbS2; }
bool isTerrestrial(DeliverySystem s) { return s == DeliverySystem::DvbT || s == DeliverySystem::DvbT2; }
bool isCable(DeliverySystem s) { return s == DeliverySystem::DvbC || s == DeliverySystem::DvbC2; }

QString formatQueryNumber(double value)
{
    QString s = QString::number(value, 'f', 6);
    while (s.endsWith(u'0'))
        s.chop(1);
    if (s.endsWith(u'.'))
        s.chop(1);
    return s;
}

QString PidList::toQueryValue() const
{
    switch (mode) {
    case Mode::All:
        return QStringLiteral("all");
    case Mode::None:
        return QStringLiteral("none");
    case Mode::List:
        break;
    }
    return pids.isEmpty() ? QStringLiteral("none") : pidCsv(pids);
}

std::optional<PidList> PidList::parse(QStringView s)
{
    s = s.trimmed();
    if (s.compare(u"all", Qt::CaseInsensitive) == 0)
        return all();
    if (s.compare(u"none", Qt::CaseInsensitive) == 0 || s.isEmpty())
        return none();
    const auto list = parsePidCsv(s);
    if (!list)
        return std::nullopt;
    return of(*list);
}

QString TuneRequest::toQuery() const
{
    QStringList parts;
    auto add = [&parts](const char *name, const QString &value) {
        parts.append(QLatin1String(name) + u'=' + value);
    };

    const bool dvbs = msys == DeliverySystem::DvbS;

    // This order matches the examples in the spec and the lists servers publish.
    if (src)
        add("src", QString::number(*src));
    if (fe)
        add("fe", QString::number(*fe));
    if (freq)
        add("freq", formatQueryNumber(*freq));
    if (pol)
        add("pol", toQueryValue(*pol));
    if (dvbs)
        add("ro", toQueryValue(RollOff::R035));
    else if (ro)
        add("ro", toQueryValue(*ro));
    if (bw)
        add("bw", formatQueryNumber(*bw));
    if (msys)
        add("msys", toQueryValue(*msys));
    if (c2tft)
        add("c2tft", QString::number(*c2tft));
    if (tmode)
        add("tmode", toQueryValue(*tmode));
    if (dvbs)
        add("mtype", toQueryValue(Modulation::Qpsk));
    else if (mtype)
        add("mtype", toQueryValue(*mtype));
    if (dvbs)
        add("plts", QStringLiteral("off"));
    else if (plts)
        add("plts", *plts ? QStringLiteral("on") : QStringLiteral("off"));
    if (sr)
        add("sr", QString::number(*sr));
    if (gi)
        add("gi", toQueryValue(*gi));
    if (fec)
        add("fec", toQueryValue(*fec));
    if (ds)
        add("ds", QString::number(*ds));
    if (plp)
        add("plp", QString::number(*plp));
    if (t2id)
        add("t2id", QString::number(*t2id));
    if (sm)
        add("sm", *sm ? QStringLiteral("1") : QStringLiteral("0"));
    if (specinv)
        add("specinv", *specinv ? QStringLiteral("1") : QStringLiteral("0"));
    if (pids)
        add("pids", pids->toQueryValue());
    if (addpids)
        add("addpids", pidCsv(*addpids));
    if (delpids)
        add("delpids", pidCsv(*delpids));
    for (const auto &[name, value] : unknown)
        parts.append(name + u'=' + value);

    return parts.join(u'&');
}

std::optional<TuneRequest> TuneRequest::fromQuery(QStringView query, QString *error)
{
    query = query.trimmed();
    if (query.startsWith(u'?'))
        query = query.mid(1);

    TuneRequest r;
    QSet<QString> seen;
    QStringList bad;

    for (QStringView pair : query.split(u'&', Qt::SkipEmptyParts)) {
        const qsizetype eq = pair.indexOf(u'=');
        const QString name = (eq < 0 ? pair : pair.left(eq)).trimmed().toString().toLower();
        const QString decoded = eq < 0 ? QString() : QUrl::fromPercentEncoding(pair.mid(eq + 1).toUtf8());
        const QStringView value(decoded);

        if (name.isEmpty())
            continue;
        if (seen.contains(name)) {
            if (error)
                *error = QStringLiteral("duplicate attribute: %1").arg(name);
            return std::nullopt;
        }
        seen.insert(name);

        bool ok = true;
        if (name == u"src")
            ok = assign(r.src, parseInt(value, 1, 255));
        else if (name == u"fe")
            ok = assign(r.fe, parseInt(value, 1, 65535));
        else if (name == u"freq")
            ok = assign(r.freq, parsePositive(value));
        else if (name == u"msys")
            ok = assign(r.msys, parseDeliverySystem(value));
        else if (name == u"pol")
            ok = assign(r.pol, parsePolarization(value));
        else if (name == u"ro")
            ok = assign(r.ro, parseRollOff(value));
        else if (name == u"mtype")
            ok = assign(r.mtype, parseModulation(value));
        else if (name == u"plts")
            ok = assign(r.plts, parseOnOff(value));
        else if (name == u"sr")
            ok = assign(r.sr, parseInt(value, 1, 1000000));
        else if (name == u"fec")
            ok = assign(r.fec, parseFec(value));
        else if (name == u"bw")
            ok = assign(r.bw, parsePositive(value));
        else if (name == u"tmode")
            ok = assign(r.tmode, parseTransmissionMode(value));
        else if (name == u"gi")
            ok = assign(r.gi, parseGuardInterval(value));
        else if (name == u"plp")
            ok = assign(r.plp, parseInt(value, 0, 255));
        else if (name == u"t2id")
            ok = assign(r.t2id, parseInt(value, 0, 65535));
        else if (name == u"sm")
            ok = assign(r.sm, parseZeroOne(value));
        else if (name == u"c2tft")
            ok = assign(r.c2tft, parseInt(value, 0, 2));
        else if (name == u"ds")
            ok = assign(r.ds, parseInt(value, 0, 255));
        else if (name == u"specinv")
            ok = assign(r.specinv, parseZeroOne(value));
        else if (name == u"pids")
            ok = assign(r.pids, PidList::parse(value));
        else if (name == u"addpids")
            ok = assign(r.addpids, parsePidCsv(value));
        else if (name == u"delpids")
            ok = assign(r.delpids, parsePidCsv(value));
        else
            r.unknown.append({name, decoded});

        if (!ok)
            bad.append(name);
    }

    if (!bad.isEmpty()) {
        if (error)
            *error = QStringLiteral("invalid value for: %1").arg(bad.join(u' '));
        return std::nullopt;
    }
    return r;
}

QString TuneRequest::validate() const
{
    if (pids && (addpids || delpids))
        return QStringLiteral("pids cannot be combined with addpids or delpids");
    if (src && (*src < 1 || *src > 255))
        return QStringLiteral("src out of range");
    if (fe && (*fe < 1 || *fe > 65535))
        return QStringLiteral("fe out of range");
    auto pidsInRange = [](const QList<quint16> &list) {
        return std::all_of(list.begin(), list.end(), [](quint16 p) { return p <= 8191; });
    };
    if ((pids && !pidsInRange(pids->pids)) || (addpids && !pidsInRange(*addpids))
        || (delpids && !pidsInRange(*delpids)))
        return QStringLiteral("PID out of range");
    return {};
}

bool TuneRequest::operator==(const TuneRequest &o) const
{
    return src == o.src && fe == o.fe && freq == o.freq && msys == o.msys && pol == o.pol && ro == o.ro
        && plts == o.plts && fec == o.fec && mtype == o.mtype && sr == o.sr && bw == o.bw
        && tmode == o.tmode && gi == o.gi && plp == o.plp && t2id == o.t2id && sm == o.sm
        && c2tft == o.c2tft && ds == o.ds && specinv == o.specinv && pids == o.pids
        && addpids == o.addpids && delpids == o.delpids && unknown == o.unknown;
}

}
