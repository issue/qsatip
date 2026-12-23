// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/satip_export.h>

#include <QByteArray>
#include <QtGlobal>

#include <array>
#include <functional>
#include <optional>

namespace satip {

// RFC 3550 fixed header. The payload starts after CSRCs and the extension,
// and ends before the padding.
struct SATIP_EXPORT RtpHeader
{
    bool marker = false;
    quint8 payloadType = 0;
    quint16 sequence = 0;
    quint32 timestamp = 0;
    quint32 ssrc = 0;
    int payloadOffset = 0;
    int payloadSize = 0;

    static std::optional<RtpHeader> parse(const char *data, qsizetype size);
};

struct SATIP_EXPORT RtpCounters
{
    quint64 packets = 0;      // accepted packets, empty ones included
    quint64 emptyPackets = 0; // packets without payload (spec 3.6.1: no signal or no PIDs)
    quint64 lost = 0;         // never arrived inside the reorder window
    quint64 reordered = 0;    // arrived late but still in time to be put back in order
    quint64 duplicates = 0;   // a sequence number seen before
    quint64 late = 0;         // arrived after its slot was given up as lost
    quint64 resyncs = 0;      // jumps too large to be loss, such as a server restart
};

// Puts RTP packets back in sequence order within a small window and counts
// what went wrong. Payloads are handed on in order through the callback.
class SATIP_EXPORT RtpReorderBuffer
{
public:
    using Output = std::function<void(const char *data, qsizetype size)>;

    static constexpr int Window = 16;
    // A jump of more than this many packets is taken as a new stream, not loss.
    static constexpr int MaxGap = 1000;

    explicit RtpReorderBuffer(Output output) : m_output(std::move(output)) {}

    void push(quint16 sequence, const char *payload, qsizetype size);
    // Hands on whatever is still held, counting the holes as lost.
    void flush();
    void reset();

    const RtpCounters &counters() const { return m_counters; }

private:
    struct Slot
    {
        bool used = false;
        QByteArray data;
    };

    void advance();
    void countAccepted(quint16 sequence, qsizetype size);

    Output m_output;
    RtpCounters m_counters;
    std::array<Slot, Window> m_slots;
    bool m_started = false;
    quint16 m_next = 0;    // the sequence number to hand on next
    quint16 m_highest = 0; // the highest one accepted so far
    int m_held = 0;
};

}
