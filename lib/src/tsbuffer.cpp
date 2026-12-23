// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/tsbuffer.h>

#include <algorithm>
#include <cstring>
#include <utility>

namespace satip {

namespace {
constexpr qsizetype TapCapacity = 4 * 1024 * 1024;
}

TsBuffer::TsBuffer(qsizetype capacity)
    : m_capacity(std::max<qsizetype>(capacity / TsPacketSize * TsPacketSize, TsPacketSize))
{
    m_data.resize(m_capacity);
}

void TsBuffer::setDataCallback(std::function<void()> callback)
{
    QMutexLocker lock(&m_mutex);
    m_callback = std::move(callback);
}

void TsBuffer::write(const char *data, qsizetype size)
{
    if (size <= 0)
        return;
    std::function<void()> notify;
    {
        QMutexLocker lock(&m_mutex);
        m_written += quint64(size);
        if (size > m_capacity) {
            // Keep only the newest part.
            const qsizetype skip = (size - m_capacity + TsPacketSize - 1) / TsPacketSize * TsPacketSize;
            m_dropped += quint64(skip);
            data += skip;
            size -= skip;
        }
        const qsizetype free = m_capacity - m_size;
        if (size > free) {
            qsizetype drop = (size - free + TsPacketSize - 1) / TsPacketSize * TsPacketSize;
            drop = std::min(drop, m_size);
            m_head = (m_head + drop) % m_capacity;
            m_size -= drop;
            m_dropped += quint64(drop);
        }
        qsizetype tail = (m_head + m_size) % m_capacity;
        const qsizetype first = std::min(size, m_capacity - tail);
        std::memcpy(m_data.data() + tail, data, size_t(first));
        if (first < size)
            std::memcpy(m_data.data(), data + first, size_t(size - first));
        m_size += size;

        countLocked(data, size);

        if (!m_notified) {
            m_notified = true;
            notify = m_callback;
        }
        m_dataReady.wakeAll();
    }
    if (notify)
        notify();
}

qsizetype TsBuffer::readLocked(char *data, qsizetype maxSize)
{
    // Any read re-arms the callback, so data written after it is announced
    // even when the reader left something behind.
    m_notified = false;
    const qsizetype n = std::min(maxSize, m_size);
    if (n <= 0)
        return 0;
    const qsizetype first = std::min(n, m_capacity - m_head);
    std::memcpy(data, m_data.constData() + m_head, size_t(first));
    if (first < n)
        std::memcpy(data + first, m_data.constData(), size_t(n - first));
    m_head = (m_head + n) % m_capacity;
    m_size -= n;
    return n;
}

qsizetype TsBuffer::read(char *data, qsizetype maxSize)
{
    QMutexLocker lock(&m_mutex);
    return readLocked(data, maxSize);
}

QByteArray TsBuffer::readAll()
{
    QMutexLocker lock(&m_mutex);
    QByteArray out(m_size, Qt::Uninitialized);
    readLocked(out.data(), out.size());
    return out;
}

bool TsBuffer::waitForData(int timeoutMs)
{
    QMutexLocker lock(&m_mutex);
    if (m_size == 0)
        m_dataReady.wait(&m_mutex, QDeadlineTimer(timeoutMs));
    return m_size > 0;
}

void TsBuffer::wakeReaders()
{
    QMutexLocker lock(&m_mutex);
    m_dataReady.wakeAll();
}

qsizetype TsBuffer::bytesAvailable() const
{
    QMutexLocker lock(&m_mutex);
    return m_size;
}

void TsBuffer::clear()
{
    QMutexLocker lock(&m_mutex);
    m_head = 0;
    m_size = 0;
    m_notified = false;
}

quint64 TsBuffer::bytesWritten() const
{
    QMutexLocker lock(&m_mutex);
    return m_written;
}

quint64 TsBuffer::bytesDropped() const
{
    QMutexLocker lock(&m_mutex);
    return m_dropped;
}

void TsBuffer::countLocked(const char *data, qsizetype size)
{
    if (m_pids.empty())
        m_pids.resize(8192);
    const bool tap = !m_tapPids.isEmpty();
    for (qsizetype i = 0; i + TsPacketSize <= size; i += TsPacketSize) {
        const auto *p = reinterpret_cast<const uchar *>(data + i);
        if (p[0] != 0x47)
            continue;
        const quint16 pid = quint16((p[1] & 0x1f) << 8 | p[2]);
        PidCounter &c = m_pids[pid];
        ++c.packets;
        if (p[1] & 0x80) {
            ++m_transportErrors;
        } else if (pid != 0x1fff) {
            const int afc = (p[3] >> 4) & 3;
            const bool payload = afc & 1;
            const bool discontinuity = (afc & 2) && p[4] > 0 && (p[5] & 0x80);
            const qint8 cc = qint8(p[3] & 0x0f);
            if (payload) {
                // The same counter twice is an allowed duplicate.
                if (c.lastCounter >= 0 && !discontinuity && cc != c.lastCounter)
                    c.continuityErrors += quint64((cc - c.lastCounter - 1 + 16) % 16);
                c.lastCounter = cc;
                c.scrambled = (p[3] & 0xc0) != 0;
            }
        }
        if (tap && m_tapPids.contains(pid) && m_tapped.size() < TapCapacity)
            m_tapped.append(data + i, TsPacketSize);
    }
}

QList<TsPidStatistics> TsBuffer::pidStatistics() const
{
    QMutexLocker lock(&m_mutex);
    QList<TsPidStatistics> list;
    for (size_t pid = 0; pid < m_pids.size(); ++pid) {
        const PidCounter &c = m_pids[pid];
        if (c.packets)
            list << TsPidStatistics{quint16(pid), c.packets, c.continuityErrors, c.scrambled};
    }
    return list;
}

quint64 TsBuffer::transportErrors() const
{
    QMutexLocker lock(&m_mutex);
    return m_transportErrors;
}

void TsBuffer::resetStatistics()
{
    QMutexLocker lock(&m_mutex);
    m_pids.clear();
    m_transportErrors = 0;
}

void TsBuffer::setTapPids(const QList<quint16> &pids)
{
    QMutexLocker lock(&m_mutex);
    m_tapPids = pids;
    if (pids.isEmpty())
        m_tapped.clear();
}

QByteArray TsBuffer::takeTapped()
{
    QMutexLocker lock(&m_mutex);
    return std::exchange(m_tapped, QByteArray());
}

}
