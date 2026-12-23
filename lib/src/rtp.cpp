// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/rtp.h>

#include <QtEndian>

namespace satip {

std::optional<RtpHeader> RtpHeader::parse(const char *data, qsizetype size)
{
    if (size < 12)
        return std::nullopt;
    const auto *p = reinterpret_cast<const uchar *>(data);
    if ((p[0] >> 6) != 2)
        return std::nullopt;
    const bool padding = p[0] & 0x20;
    const bool extension = p[0] & 0x10;
    const int csrcCount = p[0] & 0x0f;

    RtpHeader h;
    h.marker = p[1] & 0x80;
    h.payloadType = p[1] & 0x7f;
    h.sequence = qFromBigEndian<quint16>(p + 2);
    h.timestamp = qFromBigEndian<quint32>(p + 4);
    h.ssrc = qFromBigEndian<quint32>(p + 8);

    qsizetype offset = 12 + 4 * csrcCount;
    if (extension) {
        if (offset + 4 > size)
            return std::nullopt;
        offset += 4 + 4 * qsizetype(qFromBigEndian<quint16>(p + offset + 2));
    }
    qsizetype end = size;
    if (padding) {
        const int pad = p[size - 1];
        if (pad == 0)
            return std::nullopt;
        end -= pad;
    }
    if (offset > end)
        return std::nullopt;
    h.payloadOffset = int(offset);
    h.payloadSize = int(end - offset);
    return h;
}

void RtpReorderBuffer::reset()
{
    for (Slot &s : m_slots) {
        s.used = false;
        s.data.clear();
    }
    m_started = false;
    m_held = 0;
}

void RtpReorderBuffer::advance()
{
    Slot &s = m_slots[m_next % Window];
    if (s.used) {
        if (!s.data.isEmpty())
            m_output(s.data.constData(), s.data.size());
        s.used = false;
        s.data.clear();
        --m_held;
    } else {
        ++m_counters.lost;
    }
    ++m_next;
}

void RtpReorderBuffer::push(quint16 sequence, const char *payload, qsizetype size)
{
    if (!m_started) {
        m_started = true;
        m_next = sequence;
        m_highest = sequence;
    }

    const qint16 distance = qint16(quint16(sequence - m_next));

    if (distance < 0) {
        if (-distance > MaxGap) {
            flush();
            m_next = sequence;
            m_highest = sequence;
            ++m_counters.resyncs;
        } else {
            // Its slot was given up already, or it was handed on before.
            ++m_counters.late;
            return;
        }
    } else if (distance > MaxGap) {
        flush();
        m_next = sequence;
        m_highest = sequence;
        ++m_counters.resyncs;
    }

    if (sequence == m_next && m_held == 0) {
        // The common case: in order, nothing waiting.
        countAccepted(sequence, size);
        if (size > 0)
            m_output(payload, size);
        ++m_next;
        return;
    }

    // Give up on the oldest holes until the packet fits in the window.
    while (quint16(sequence - m_next) >= Window)
        advance();

    Slot &slot = m_slots[sequence % Window];
    if (slot.used) {
        ++m_counters.duplicates;
        return;
    }
    countAccepted(sequence, size);
    slot.used = true;
    slot.data = QByteArray(payload, size);
    ++m_held;
    while (m_slots[m_next % Window].used)
        advance();
}

void RtpReorderBuffer::countAccepted(quint16 sequence, qsizetype size)
{
    ++m_counters.packets;
    if (size == 0)
        ++m_counters.emptyPackets;
    if (qint16(quint16(sequence - m_highest)) < 0)
        ++m_counters.reordered;
    else
        m_highest = sequence;
}

void RtpReorderBuffer::flush()
{
    while (m_held > 0)
        advance();
}

}
