// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/satip_export.h>

#include <QByteArray>
#include <QList>
#include <QMutex>
#include <QWaitCondition>

#include <functional>
#include <vector>

namespace satip {

// What came in on one PID.
struct SATIP_EXPORT TsPidStatistics
{
    quint16 pid = 0;
    quint64 packets = 0;
    quint64 continuityErrors = 0; // missing packets seen from the counter
    bool scrambled = false;       // the last packet with payload was
};

// A byte ring buffer between the thread that receives a stream and the one
// that reads it. When the reader falls behind, the oldest data is dropped in
// whole TS packets, so reads stay aligned as long as writes are.
class SATIP_EXPORT TsBuffer
{
public:
    static constexpr qsizetype DefaultCapacity = 32 * 1024 * 1024;
    static constexpr int TsPacketSize = 188;

    explicit TsBuffer(qsizetype capacity = DefaultCapacity);

    // Called from the writing thread after a write, unless it was called
    // already and nothing was read since.
    void setDataCallback(std::function<void()> callback);

    void write(const char *data, qsizetype size);
    qsizetype read(char *data, qsizetype maxSize);
    QByteArray readAll();
    qsizetype bytesAvailable() const;
    void clear();

    // For readers in a thread of their own: blocks until there is data, the
    // timeout passes or wakeReaders() is called. True when data is there.
    bool waitForData(int timeoutMs);
    void wakeReaders();

    // A second reader for a few PIDs (the EPG, for instance): packets of these
    // PIDs are also copied aside, up to 4 MB, and taken with takeTapped().
    void setTapPids(const QList<quint16> &pids);
    QByteArray takeTapped();

    // Counted for everything written, before any drop.
    QList<TsPidStatistics> pidStatistics() const;
    quint64 transportErrors() const; // packets with the error indicator set
    void resetStatistics();

    qsizetype capacity() const { return m_capacity; }
    quint64 bytesWritten() const;
    quint64 bytesDropped() const;

private:
    qsizetype readLocked(char *data, qsizetype maxSize);
    void countLocked(const char *data, qsizetype size);

    struct PidCounter
    {
        quint64 packets = 0;
        quint64 continuityErrors = 0;
        qint8 lastCounter = -1;
        bool scrambled = false;
    };

    mutable QMutex m_mutex;
    QWaitCondition m_dataReady;
    QByteArray m_data;
    qsizetype m_capacity;
    qsizetype m_head = 0; // next read position
    qsizetype m_size = 0;
    quint64 m_written = 0;
    quint64 m_dropped = 0;
    bool m_notified = false;
    std::function<void()> m_callback;
    QList<quint16> m_tapPids;
    QByteArray m_tapped;
    std::vector<PidCounter> m_pids;
    quint64 m_transportErrors = 0;
};

}
