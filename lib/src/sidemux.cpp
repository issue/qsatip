// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/si.h>

namespace satip::si {

namespace {
constexpr int PacketSize = 188;
constexpr int MaxSectionSize = 4096;
}

quint16 Section::tableIdExtension() const
{
    return data.size() >= 5 ? quint16(uchar(data.at(3)) << 8 | uchar(data.at(4))) : 0;
}

quint8 Section::version() const
{
    return data.size() >= 6 ? (uchar(data.at(5)) >> 1) & 0x1f : 0;
}

bool Section::currentNext() const
{
    return data.size() >= 6 ? uchar(data.at(5)) & 1 : true;
}

quint8 Section::sectionNumber() const
{
    return data.size() >= 7 ? uchar(data.at(6)) : 0;
}

quint8 Section::lastSectionNumber() const
{
    return data.size() >= 8 ? uchar(data.at(7)) : 0;
}

const uchar *Section::payload() const
{
    return reinterpret_cast<const uchar *>(data.constData()) + (longForm() ? 8 : 3);
}

int Section::payloadSize() const
{
    const int size = int(data.size()) - (longForm() ? 12 : 3);
    return size < 0 ? 0 : size;
}

void SectionDemux::addPid(quint16 pid)
{
    if (!m_pids.contains(pid))
        m_pids.insert(pid, PidState{});
}

void SectionDemux::removePid(quint16 pid)
{
    m_pids.remove(pid);
}

void SectionDemux::reset()
{
    for (PidState &s : m_pids)
        s = PidState{};
    m_partial.clear();
}

void SectionDemux::feed(const char *data, qsizetype size)
{
    const auto *p = reinterpret_cast<const uchar *>(data);
    qsizetype pos = 0;
    if (!m_partial.isEmpty()) {
        const qsizetype need = PacketSize - m_partial.size();
        if (size < need) {
            m_partial.append(data, size);
            return;
        }
        m_partial.append(data, need);
        feedPacket(reinterpret_cast<const uchar *>(m_partial.constData()));
        m_partial.clear();
        pos = need;
    }
    while (pos < size) {
        if (p[pos] != 0x47) {
            ++pos; // lost sync: look for the next packet start
            continue;
        }
        if (size - pos < PacketSize) {
            m_partial = QByteArray(data + pos, size - pos);
            return;
        }
        feedPacket(p + pos);
        pos += PacketSize;
    }
}

void SectionDemux::feedPacket(const uchar *p)
{
    if (p[1] & 0x80)
        return; // transport error
    const quint16 pid = quint16((p[1] & 0x1f) << 8 | p[2]);
    auto it = m_pids.find(pid);
    if (it == m_pids.end())
        return;
    PidState &state = *it;

    const bool unitStart = p[1] & 0x40;
    const int afc = (p[3] >> 4) & 3;
    const int cc = p[3] & 0x0f;
    if (afc == 0 || afc == 2)
        return; // no payload, and the counter does not move

    if (state.lastCc >= 0) {
        if (cc == state.lastCc)
            return; // a duplicate
        if (cc != ((state.lastCc + 1) & 0x0f)) {
            ++m_ccErrors;
            state.buffer.clear();
            state.collecting = false;
        }
    }
    state.lastCc = cc;

    int offset = 4;
    if (afc == 3)
        offset += 1 + p[4];
    if (offset >= PacketSize)
        return;
    const uchar *payload = p + offset;
    int length = PacketSize - offset;

    if (unitStart) {
        const int pointer = payload[0];
        ++payload;
        --length;
        if (pointer > length) {
            state.buffer.clear();
            state.collecting = false;
            return;
        }
        if (state.collecting && pointer > 0)
            collect(pid, state, payload, pointer);
        state.buffer.clear();
        state.collecting = true;
        collect(pid, state, payload + pointer, length - pointer);
    } else if (state.collecting) {
        collect(pid, state, payload, length);
    }
}

void SectionDemux::collect(quint16 pid, PidState &state, const uchar *data, int size)
{
    state.buffer.append(reinterpret_cast<const char *>(data), size);
    while (state.collecting && state.buffer.size() >= 3) {
        const auto *b = reinterpret_cast<const uchar *>(state.buffer.constData());
        if (b[0] == 0xff) {
            // Stuffing: nothing more in this packet.
            state.buffer.clear();
            state.collecting = false;
            return;
        }
        const int total = 3 + ((b[1] & 0x0f) << 8 | b[2]);
        if (total > MaxSectionSize) {
            state.buffer.clear();
            state.collecting = false;
            return;
        }
        if (state.buffer.size() < total)
            return;
        Section s;
        s.pid = pid;
        s.data = state.buffer.left(total);
        state.buffer.remove(0, total);
        // TDT has no CRC; all long sections and the TOT have one.
        const bool hasCrc = s.longForm() || s.tableId() == TableId::Tot;
        if (hasCrc && crc32(s.data.constData(), s.data.size()) != 0) {
            ++m_crcErrors;
            continue;
        }
        if (m_callback)
            m_callback(s);
        // The callback may have removed this PID.
        if (!m_pids.contains(pid))
            return;
    }
}

}
