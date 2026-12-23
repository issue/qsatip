// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/signalstatus.h>

#include <QByteArray>

#include <cstring>

namespace satip {

namespace {

std::optional<int> toInt(QStringView s)
{
    bool ok = false;
    const int v = s.trimmed().toInt(&ok);
    return ok ? std::optional<int>(v) : std::nullopt;
}

std::optional<double> toDouble(QStringView s)
{
    bool ok = false;
    const double v = s.trimmed().toDouble(&ok);
    return ok ? std::optional<double>(v) : std::nullopt;
}

std::optional<bool> onOff(QStringView s)
{
    if (s.trimmed().compare(u"on", Qt::CaseInsensitive) == 0)
        return true;
    if (s.trimmed().compare(u"off", Qt::CaseInsensitive) == 0)
        return false;
    return std::nullopt;
}

std::optional<bool> zeroOne(QStringView s)
{
    if (s.trimmed() == u"1")
        return true;
    if (s.trimmed() == u"0")
        return false;
    return std::nullopt;
}

// Field values that do not parse stay unset; the level, lock and quality are
// what matters and should not be lost to an odd modulation string.
void readSatellite(const QList<QStringView> &f, TuneRequest &t)
{
    t.pol = parsePolarization(f.value(5));
    t.mtype = parseModulation(f.value(7));
    t.plts = onOff(f.value(8));
    t.ro = parseRollOff(f.value(9));
    t.sr = toInt(f.value(10));
    t.fec = parseFec(f.value(11));
}

void readTerrestrial(const QList<QStringView> &f, TuneRequest &t)
{
    t.bw = toDouble(f.value(5));
    t.tmode = parseTransmissionMode(f.value(7));
    t.mtype = parseModulation(f.value(8));
    t.gi = parseGuardInterval(f.value(9));
    t.fec = parseFec(f.value(10));
    t.plp = toInt(f.value(11));
    t.t2id = toInt(f.value(12));
    t.sm = zeroOne(f.value(13));
}

void readCable(const QList<QStringView> &f, TuneRequest &t)
{
    t.bw = toDouble(f.value(5));
    t.mtype = parseModulation(f.value(7));
    t.sr = toInt(f.value(8));
    t.c2tft = toInt(f.value(9));
    t.ds = toInt(f.value(10));
    t.plp = toInt(f.value(11));
    t.specinv = zeroOne(f.value(12));
}

}

std::optional<SignalStatus> SignalStatus::fromFmtp(QStringView text, QString *error)
{
    SignalStatus s;
    bool haveTuner = false;

    for (QStringView part : text.trimmed().split(u';', Qt::SkipEmptyParts)) {
        const qsizetype eq = part.indexOf(u'=');
        if (eq < 0)
            continue;
        const QStringView name = part.left(eq).trimmed();
        const QStringView value = part.mid(eq + 1).trimmed();

        if (name == u"ver") {
            const qsizetype dot = value.indexOf(u'.');
            s.versionMajor = toInt(dot < 0 ? value : value.left(dot)).value_or(0);
            s.versionMinor = dot < 0 ? 0 : toInt(value.mid(dot + 1)).value_or(0);
        } else if (name == u"src") {
            s.src = toInt(value);
        } else if (name == u"tuner") {
            const QList<QStringView> f = value.split(u',');
            if (f.size() < 5) {
                if (error)
                    *error = QStringLiteral("tuner has %1 fields").arg(f.size());
                return std::nullopt;
            }
            s.fe = toInt(f[0]).value_or(0);
            s.level = qBound(0, toInt(f[1]).value_or(0), 255);
            s.lock = toInt(f[2]).value_or(0) == 1;
            s.quality = qBound(0, toInt(f[3]).value_or(0), 15);
            if (const auto freq = toDouble(f[4]); freq && *freq > 0)
                s.tuning.freq = freq;
            s.tuning.msys = parseDeliverySystem(f.value(6));
            if (s.tuning.msys) {
                if (isSatellite(*s.tuning.msys))
                    readSatellite(f, s.tuning);
                else if (isTerrestrial(*s.tuning.msys))
                    readTerrestrial(f, s.tuning);
                else
                    readCable(f, s.tuning);
            }
            haveTuner = true;
        } else if (name == u"pids") {
            s.pids = PidList::parse(value);
        }
    }

    if (!haveTuner) {
        if (error)
            *error = QStringLiteral("no tuner field");
        return std::nullopt;
    }
    if (s.src)
        s.tuning.src = s.src;
    return s;
}

std::optional<QByteArray> findSes1String(QByteArrayView compound)
{
    qsizetype offset = 0;
    while (compound.size() - offset >= 4) {
        const auto *p = reinterpret_cast<const quint8 *>(compound.data() + offset);
        if ((p[0] >> 6) != 2)
            return std::nullopt;
        const quint8 type = p[1];
        const qsizetype size = ((qsizetype(p[2]) << 8 | p[3]) + 1) * 4;
        if (size > compound.size() - offset)
            return std::nullopt;

        if (type == 204 && size >= 16 && std::memcmp(p + 8, "SES1", 4) == 0) {
            qsizetype length = qsizetype(p[14]) << 8 | p[15];
            length = qMin(length, size - 16);
            QByteArray s(reinterpret_cast<const char *>(p + 16), length);
            while (s.endsWith('\0'))
                s.chop(1);
            return s;
        }
        offset += size;
    }
    return std::nullopt;
}

std::optional<SignalStatus> parseRtcpSignalStatus(QByteArrayView compound)
{
    const auto text = findSes1String(compound);
    if (!text)
        return std::nullopt;
    return SignalStatus::fromFmtp(QString::fromUtf8(*text));
}

std::optional<SdpDescription> SdpDescription::parse(QByteArrayView sdp, QString *error)
{
    SdpDescription d;
    SdpStream *stream = nullptr;

    for (const QByteArray &raw : QByteArray(sdp.data(), sdp.size()).split('\n')) {
        const QString line = QString::fromUtf8(raw.trimmed());
        if (line.size() < 2 || line.at(1) != u'=')
            continue;
        const QChar type = line.at(0);
        const QStringView value = QStringView(line).mid(2);

        if (type == u'o') {
            // o=- <id> <version> IN IP4 <address>
            const QList<QStringView> f = value.split(u' ', Qt::SkipEmptyParts);
            if (f.size() >= 6)
                d.origin.setAddress(f[5].toString());
        } else if (type == u's') {
            const qsizetype space = value.indexOf(u' ');
            if (value.startsWith(u"SatIPServer:") && space > 0) {
                for (QStringView n : value.mid(space + 1).split(u',', Qt::SkipEmptyParts))
                    d.frontends.append(toInt(n).value_or(0));
            }
        } else if (type == u'm') {
            // m=video <port> RTP/AVP 33
            d.streams.append(SdpStream{});
            stream = &d.streams.last();
            const QList<QStringView> f = value.split(u' ', Qt::SkipEmptyParts);
            stream->port = toInt(f.value(1)).value_or(0);
        } else if (stream && type == u'c') {
            // c=IN IP4 <address>[/<ttl>]
            const QList<QStringView> f = value.split(u' ', Qt::SkipEmptyParts);
            QStringView addr = f.value(2);
            const qsizetype slash = addr.indexOf(u'/');
            if (slash >= 0) {
                stream->ttl = toInt(addr.mid(slash + 1));
                addr = addr.left(slash);
            }
            stream->address.setAddress(addr.toString());
        } else if (stream && type == u'a') {
            if (value.startsWith(u"control:")) {
                const QStringView control = value.mid(8);
                if (control.startsWith(u"stream="))
                    stream->streamId = toInt(control.mid(7)).value_or(-1);
            } else if (value.startsWith(u"fmtp:")) {
                const qsizetype space = value.indexOf(u' ');
                if (space > 0) {
                    stream->fmtp = value.mid(space + 1).toString();
                    stream->status = SignalStatus::fromFmtp(stream->fmtp);
                }
            } else if (value == u"sendonly") {
                stream->playing = true;
            } else if (value == u"inactive") {
                stream->playing = false;
            }
        }
    }

    if (d.frontends.isEmpty() && d.streams.isEmpty()) {
        if (error)
            *error = QStringLiteral("not a SAT>IP SDP");
        return std::nullopt;
    }
    return d;
}

}
