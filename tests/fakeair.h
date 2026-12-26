// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Transponders with PSI/SI tables, sent through a FakeRtspServer.

#include "fakeserver.h"

#include <satip/si.h>

#include <QSet>
#include <QUrlQuery>

using namespace satip;
using namespace Qt::StringLiterals;

inline QByteArray bytesOf(std::initializer_list<int> list)
{
    QByteArray b;
    for (int v : list)
        b.append(char(v));
    return b;
}

inline QByteArray section(quint8 tableId, quint16 extension, const QByteArray &payload)
{
    QByteArray s;
    const int length = 5 + int(payload.size()) + 4;
    s += bytesOf({tableId, 0xB0 | (length >> 8), length & 0xff, extension >> 8, extension & 0xff, 0xC1, 0, 0});
    s += payload;
    const quint32 crc = si::crc32(s.constData(), s.size());
    s += bytesOf({int(crc >> 24), int((crc >> 16) & 0xff), int((crc >> 8) & 0xff), int(crc & 0xff)});
    return s;
}

inline QByteArray descriptor(quint8 tag, const QByteArray &body)
{
    return QByteArray(1, char(tag)) + char(body.size()) + body;
}

inline QByteArray loop(const QByteArray &body)
{
    return bytesOf({0xF0 | int(body.size() >> 8), int(body.size() & 0xff)}) + body;
}

// TS packets for a section; the continuity counter is set when sending.
inline QList<QByteArray> packets(quint16 pid, const QByteArray &sec)
{
    QList<QByteArray> list;
    QByteArray rest = sec;
    bool first = true;
    while (!rest.isEmpty()) {
        QByteArray p(188, '\xff');
        p[0] = 0x47;
        p[1] = char((first ? 0x40 : 0) | (pid >> 8));
        p[2] = char(pid & 0xff);
        p[3] = 0x10;
        int pos = 4;
        if (first)
            p[pos++] = 0;
        const int n = qMin(int(rest.size()), 188 - pos);
        p.replace(pos, n, rest.left(n));
        rest.remove(0, n);
        list << p;
        first = false;
    }
    return list;
}

struct FakeService
{
    quint16 sid;
    QByteArray name;
    quint8 type; // 0x01 TV, 0x02 radio, 0x19 HD
    int lcn;     // 0: none
    bool scrambled = false;
};

struct FakeMux
{
    double freq;
    QString msys; // the system it locks with
    quint16 tsid;
    quint16 onid = 0x2114;
    QList<FakeService> services;
    QList<double> nitCable; // other transport streams in the NIT, as cable frequencies
    int quality = 15;
    int src = 0;        // satellite input; 0 for any
    int orbital = 0;    // tenths of a degree; adds a satellite delivery descriptor for this stream
    QString pol = QStringLiteral("h");
    bool sendPat = true;
    bool reportLock = true;
    int level = 200;    // 0 to 255

    quint16 pmtPid(quint16 sid) const { return quint16(0x100 + (sid & 0xff)); }
    quint16 videoPid(quint16 sid) const { return quint16(0x1000 + (sid & 0xff) * 4); }
    quint16 audioPid(quint16 sid) const { return quint16(0x1001 + (sid & 0xff) * 4); }

    QList<QByteArray> tsPackets() const
    {
        QList<QByteArray> out;
        QByteArray pat = bytesOf({0, 0, 0xE0, 0x10});
        for (const FakeService &s : services)
            pat += bytesOf({s.sid >> 8, s.sid & 0xff, 0xE0 | (pmtPid(s.sid) >> 8), pmtPid(s.sid) & 0xff});
        if (sendPat)
            out += packets(si::Pid::Pat, section(0x00, tsid, pat));

        QByteArray sdt = bytesOf({onid >> 8, onid & 0xff, 0xff});
        for (const FakeService &s : services) {
            const QByteArray d = descriptor(0x48, QByteArray(1, char(s.type)) + char(4) + "Prov" + char(s.name.size()) + s.name);
            sdt += bytesOf({s.sid >> 8, s.sid & 0xff, 0xFC, (s.scrambled ? 0x90 : 0x80) | int(d.size() >> 8), int(d.size() & 0xff)})
                + d;
        }
        out += packets(si::Pid::Sdt, section(0x42, tsid, sdt));

        for (const FakeService &s : services) {
            const quint16 v = videoPid(s.sid), a = audioPid(s.sid);
            QByteArray pmt = bytesOf({0xE0 | (v >> 8), v & 0xff}) + loop({});
            if (s.type != 0x02)
                pmt += bytesOf({0x1B, 0xE0 | (v >> 8), v & 0xff, 0xF0, 0x00});
            const QByteArray lang = descriptor(0x0A, QByteArray("deu") + char(0));
            pmt += bytesOf({0x03, 0xE0 | (a >> 8), a & 0xff, 0xF0, int(lang.size())}) + lang;
            out += packets(pmtPid(s.sid), section(0x02, s.sid, pmt));
        }

        // NIT: this stream with its LCNs, then the cable ones.
        QByteArray tsLoop;
        QByteArray lcns;
        for (const FakeService &s : services) {
            if (s.lcn)
                lcns += bytesOf({s.sid >> 8, s.sid & 0xff, 0xFC | (s.lcn >> 8), s.lcn & 0xff});
        }
        QByteArray own = lcns.isEmpty() ? QByteArray() : descriptor(0x83, lcns);
        if (orbital) {
            auto bcd = [](qint64 value, int digits) {
                const QString d = QStringLiteral("%1").arg(value, digits, 10, QLatin1Char('0'));
                QByteArray b;
                for (int i = 0; i + 1 < d.size(); i += 2)
                    b += char(d.at(i).digitValue() << 4 | d.at(i + 1).digitValue());
                return b;
            };
            // Frequency in 10 kHz, position, east, polarization, DVB-S2 8PSK, 22000 kS/s with FEC 3/4.
            QByteArray d = bcd(qRound64(freq * 100), 8) + bcd(qAbs(orbital), 4);
            d += char((orbital > 0 ? 0x80 : 0) | (pol == u"v" ? 0x20 : 0) | 0x04 | 0x02);
            d += bcd(2200003, 8); // 0220000 in 100 S/s, then FEC 3/4 in the last nibble
            own += descriptor(0x43, d);
        }
        tsLoop += bytesOf({tsid >> 8, tsid & 0xff, onid >> 8, onid & 0xff}) + loop(own);
        quint16 otherTsid = 0x500;
        for (double f : nitCable) {
            // BCD frequency in 100 Hz units, 256-QAM, 6900 kS/s.
            const QString digits = QStringLiteral("%1").arg(qRound(f * 10000), 8, 10, QLatin1Char('0'));
            QByteArray bcd;
            for (int i = 0; i < 8; i += 2)
                bcd += char(digits.at(i).digitValue() << 4 | digits.at(i + 1).digitValue());
            const QByteArray d = descriptor(0x44, bcd + bytesOf({0xFF, 0xF0, 0x05, 0x00, 0x69, 0x00, 0x0F}));
            tsLoop += bytesOf({otherTsid >> 8, otherTsid & 0xff, onid >> 8, onid & 0xff}) + loop(d);
            ++otherTsid;
        }
        const QByteArray name = descriptor(0x40, "TestNet");
        out += packets(si::Pid::Nit, section(0x40, 0x3001, loop(name) + loop(tsLoop)));
        return out;
    }
};

// Serves the muxes through a FakeRtspServer.
class FakeAir
{
public:
    explicit FakeAir(FakeRtspServer &server)
    {
        server.tsSource = [this](const QByteArray &query, int count) { return ts(query, count); };
        server.rtcpText = [this](const QByteArray &query) { return rtcp(query); };
    }

    QList<FakeMux> muxes;
    QList<QByteArray> tunedQueries;
    int noise = 0; // the level without a lock
    // After changing the muxes while one of them is tuned.
    void changed() { m_lastQuery.clear(); }

private:
    const FakeMux *muxFor(const QByteArray &query) const
    {
        const QUrlQuery q{QString::fromLatin1(query)};
        const double freq = q.queryItemValue(QStringLiteral("freq")).toDouble();
        const QString msys = q.queryItemValue(QStringLiteral("msys"));
        const int src = q.queryItemValue(QStringLiteral("src")).toInt();
        for (const FakeMux &m : muxes) {
            if (qAbs(m.freq - freq) < 0.5 && m.msys == msys && (m.src == 0 || m.src == src))
                return &m;
        }
        return nullptr;
    }

    QByteArray ts(const QByteArray &query, int count)
    {
        if (query != m_lastQuery) {
            m_lastQuery = query;
            tunedQueries << query;
            m_index = 0;
            m_cached = muxFor(query) ? muxFor(query)->tsPackets() : QList<QByteArray>{};
            // Only the PIDs asked for, like a real server.
            const QString pids = QUrlQuery{QString::fromLatin1(query)}.queryItemValue(QStringLiteral("pids"));
            if (!pids.isEmpty() && pids != u"all") {
                QSet<quint16> wanted;
                for (const QString &p : pids.split(u','))
                    wanted.insert(p.toUShort());
                m_cached.removeIf([&](const QByteArray &p) {
                    return !wanted.contains(quint16((uchar(p[1]) & 0x1f) << 8 | uchar(p[2])));
                });
            }
        }
        QByteArray out;
        for (int i = 0; i < count; ++i) {
            if (m_cached.isEmpty()) {
                QByteArray null(188, '\xff');
                null[0] = 0x47;
                null[1] = 0x1f;
                null[2] = '\xff';
                null[3] = 0x10;
                out += null;
                continue;
            }
            QByteArray p = m_cached.at(m_index++ % m_cached.size());
            const quint16 pid = quint16((uchar(p[1]) & 0x1f) << 8 | uchar(p[2]));
            p[3] = char(0x10 | (m_cc[pid]++ & 0x0f));
            out += p;
        }
        return out;
    }

    QByteArray rtcp(const QByteArray &query) const
    {
        const QUrlQuery q{QString::fromLatin1(query)};
        const QString freq = q.queryItemValue(QStringLiteral("freq"));
        const FakeMux *m = muxFor(query);
        const bool lock = m && m->reportLock;
        const int quality = m ? m->quality : 0;
        const QString msys = q.queryItemValue(QStringLiteral("msys"));
        QString tuner;
        if (msys == u"dvbs" || msys == u"dvbs2")
            return QStringLiteral("ver=1.0;src=%1;tuner=1,%2,%3,%4,%5,h,%6,8psk,off,0.35,22000,34;pids=0")
                .arg(q.queryItemValue(QStringLiteral("src")).toInt()).arg(lock ? m->level : noise).arg(lock).arg(quality).arg(freq, msys)
                .toLatin1();
        if (msys == u"dvbc")
            tuner = QStringLiteral("1,%1,%2,%3,%4,dvbc,256qam,6900,,,,0").arg(lock ? m->level : noise).arg(lock).arg(quality).arg(freq);
        else
            tuner = QStringLiteral("1,%1,%2,%3,%4,8,%5,32k,256qam,1/128,23,0,,0").arg(lock ? m->level : noise).arg(lock).arg(quality).arg(freq, msys);
        return QStringLiteral("ver=1.1;tuner=%1;pids=0").arg(tuner).toLatin1();
    }

    QByteArray m_lastQuery;
    QList<QByteArray> m_cached;
    int m_index = 0;
    QHash<quint16, int> m_cc;
};
