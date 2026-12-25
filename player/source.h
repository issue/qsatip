// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Where the player's demuxer reads from: a live stream (the apps have their
// own), a file (that may still grow, as a recording that runs), or the
// timeshift ring that keeps the last minutes of live TV on disk.

#include "parts.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

// A file read and written at offsets, from any thread. `scratch` files are
// new, and are deleted when closed.
class RawFile
{
public:
    RawFile(const std::string &path, bool scratch)
    {
#ifdef _WIN32
        const int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
        std::wstring wide(size_t(n > 0 ? n : 1), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wide.data(), n);
        m_handle = CreateFileW(wide.c_str(), scratch ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               scratch ? CREATE_ALWAYS : OPEN_EXISTING,
                               scratch ? FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE : FILE_ATTRIBUTE_NORMAL,
                               nullptr);
#else
        // Not for the programs the app starts.
        m_fd = scratch ? ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600)
                       : ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (scratch && m_fd >= 0)
            ::unlink(path.c_str());
#endif
    }
    ~RawFile()
    {
#ifdef _WIN32
        if (isOpen())
            CloseHandle(m_handle);
#else
        if (m_fd >= 0)
            ::close(m_fd);
#endif
    }
    RawFile(const RawFile &) = delete;
    RawFile &operator=(const RawFile &) = delete;

    bool isOpen() const
    {
#ifdef _WIN32
        return m_handle != INVALID_HANDLE_VALUE;
#else
        return m_fd >= 0;
#endif
    }

    // Bytes read or written; -1 on an error.
    int64_t read(void *data, int64_t size, int64_t offset) const
    {
#ifdef _WIN32
        OVERLAPPED at = {};
        at.Offset = DWORD(offset);
        at.OffsetHigh = DWORD(offset >> 32);
        DWORD done = 0;
        if (!ReadFile(m_handle, data, DWORD(size), &done, &at))
            return GetLastError() == ERROR_HANDLE_EOF ? 0 : -1;
        return done;
#else
        return ::pread(m_fd, data, size_t(size), offset);
#endif
    }
    int64_t write(const void *data, int64_t size, int64_t offset)
    {
#ifdef _WIN32
        OVERLAPPED at = {};
        at.Offset = DWORD(offset);
        at.OffsetHigh = DWORD(offset >> 32);
        DWORD done = 0;
        return WriteFile(m_handle, data, DWORD(size), &done, &at) ? int64_t(done) : -1;
#else
        return ::pwrite(m_fd, data, size_t(size), offset);
#endif
    }
    int64_t size() const
    {
#ifdef _WIN32
        LARGE_INTEGER n;
        return isOpen() && GetFileSizeEx(m_handle, &n) ? int64_t(n.QuadPart) : -1;
#else
        struct stat st;
        return m_fd >= 0 && ::fstat(m_fd, &st) == 0 ? int64_t(st.st_size) : -1;
#endif
    }

private:
#ifdef _WIN32
    HANDLE m_handle = INVALID_HANDLE_VALUE;
#else
    int m_fd = -1;
#endif
};

class TsSource
{
public:
    virtual ~TsSource() = default;
    // Bytes read; 0 when nothing came within timeoutMs; -1 at the end.
    virtual int read(uint8_t *data, int size, int timeoutMs) = 0;
    virtual bool canSeek() const { return false; }
    // Moves to a byte offset, kept within first() and size().
    virtual bool seek(int64_t) { return false; }
    // The first offset still there, and the end; -1 when unknown.
    virtual int64_t first() const { return 0; }
    virtual int64_t size() const { return -1; }
    virtual int64_t position() const { return 0; }
    // More is written to it while it plays.
    virtual bool growing() const { return false; }
    // Makes a waiting read() return.
    virtual void wake() {}
};

// A file, with its further parts (parts.h) as if they were one.
class FileSource : public TsSource
{
public:
    // growing: wait at the end for more, until the file stops growing.
    FileSource(const std::string &path, bool growing) : m_path(path), m_growing(growing)
    {
        while (openNext()) { }
    }
    bool isOpen() const { return part(0) != nullptr; }

    int read(uint8_t *data, int size, int timeoutMs) override
    {
        if (!isOpen())
            return -1;
        int64_t start = 0;
        for (size_t i = 0;; ++i) {
            const std::shared_ptr<RawFile> file = part(i);
            const int64_t end = start + file->size();
            // The part after it is only begun when this one is complete.
            const bool last = !part(i + 1) && !(m_growing && m_pos >= end && openNext());
            if (m_pos >= start + file->size() && !last) {
                start += file->size();
                continue;
            }
            const int64_t n = file->read(data, size, m_pos - start);
            if (n > 0) {
                m_pos += n;
                m_lastGrowth = Clock::now();
                return int(n);
            }
            if (n < 0 || !m_growing)
                return -1;
            break;
        }
        // Ten seconds without new data: the recording ended.
        if (Clock::now() - m_lastGrowth > std::chrono::seconds(10))
            return -1;
        std::unique_lock lock(m_mutex);
        m_wake.wait_for(lock, std::chrono::milliseconds(std::min(timeoutMs, 200)), [this] { return m_woken; });
        m_woken = false;
        return 0;
    }
    bool canSeek() const override { return isOpen(); }
    bool seek(int64_t offset) override
    {
        m_pos = std::clamp<int64_t>(offset, 0, std::max<int64_t>(0, size()));
        m_lastGrowth = Clock::now();
        return true;
    }
    int64_t size() const override
    {
        if (!isOpen())
            return -1;
        int64_t sum = 0;
        while (m_growing && openNext()) { }
        for (size_t i = 0; const auto file = part(i); ++i)
            sum += file->size();
        return sum;
    }
    int64_t position() const override { return m_pos; }
    bool growing() const override { return m_growing; }
    void wake() override
    {
        std::lock_guard lock(m_mutex);
        m_woken = true;
        m_wake.notify_all();
    }

private:
    using Clock = std::chrono::steady_clock;

    std::shared_ptr<RawFile> part(size_t i) const
    {
        std::lock_guard lock(m_partsMutex);
        return i < m_parts.size() ? m_parts[i] : nullptr;
    }
    // False when there is no further part (yet).
    bool openNext() const
    {
        std::lock_guard lock(m_partsMutex);
        auto file = std::make_shared<RawFile>(partPath(m_path, int(m_parts.size()) + 1), false);
        if (!file->isOpen())
            return false;
        m_parts.push_back(std::move(file));
        return true;
    }

    const std::string m_path;
    // More are found while the recording runs.
    mutable std::vector<std::shared_ptr<RawFile>> m_parts;
    mutable std::mutex m_partsMutex;
    std::atomic<int64_t> m_pos{0};
    bool m_growing;
    Clock::time_point m_lastGrowth = Clock::now();
    std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_woken = false;
};

// Writes the live stream (`input`) into a file used as a ring of `capacity`
// bytes, on a thread of its own, so it goes on while the player is paused. Offsets
// count from the start of the stream; the last `capacity` bytes are kept.
// Without a path the ring is kept in memory.
class RingSource : public TsSource
{
public:
    RingSource(std::shared_ptr<TsSource> input, const std::string &path, int64_t capacity)
        : m_input(std::move(input)), m_capacity(capacity - capacity % 188)
    {
        if (path.empty())
            m_memory.resize(size_t(m_capacity));
        else
            m_file = std::make_unique<RawFile>(path, true);
        m_started = Clock::now();
        if (!m_memory.empty() || (m_file && m_file->isOpen()))
            m_writer = std::thread([this] { write(); });
    }
    ~RingSource() override
    {
        m_stop = true;
        m_input->wake();
        wake();
        if (m_writer.joinable())
            m_writer.join();
    }

    int read(uint8_t *data, int size, int timeoutMs) override
    {
        std::unique_lock lock(m_mutex);
        if (m_read < firstLocked())
            m_read = firstLocked();
        if (m_read >= m_written) {
            m_changed.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                               [this] { return m_stop || m_woken || m_read < m_written; });
            m_woken = false;
            if (m_stop)
                return -1;
            if (m_read >= m_written)
                return 0;
        }
        const int64_t at = m_read % m_capacity;
        const int64_t n = std::min<int64_t>({int64_t(size), m_written - m_read, m_capacity - at});
        lock.unlock();
        const int64_t got = readAt(data, n, at);
        lock.lock();
        if (got <= 0)
            return m_stop ? -1 : 0;
        m_read += got;
        return int(got);
    }
    bool canSeek() const override { return true; }
    bool seek(int64_t offset) override
    {
        std::lock_guard lock(m_mutex);
        m_read = std::clamp(offset - offset % 188, firstLocked(), m_written);
        return true;
    }
    int64_t first() const override
    {
        std::lock_guard lock(m_mutex);
        return firstLocked();
    }
    int64_t size() const override
    {
        std::lock_guard lock(m_mutex);
        return m_written;
    }
    int64_t position() const override
    {
        std::lock_guard lock(m_mutex);
        return m_read;
    }
    void wake() override
    {
        std::lock_guard lock(m_mutex);
        m_woken = true;
        m_changed.notify_all();
    }

    // Seconds since the ring started at which an offset arrived, from the
    // marks the writer sets twice a second.
    double timeOf(int64_t offset) const
    {
        std::lock_guard lock(m_mutex);
        if (m_marks.empty())
            return 0;
        auto it = std::lower_bound(m_marks.begin(), m_marks.end(), offset,
                                   [](const Mark &m, int64_t o) { return m.offset < o; });
        if (it == m_marks.end())
            return m_marks.back().time;
        return it->time;
    }
    // The offset that arrived at a time, as from timeOf().
    int64_t offsetAt(double time) const
    {
        std::lock_guard lock(m_mutex);
        auto it = std::lower_bound(m_marks.begin(), m_marks.end(), time,
                                   [](const Mark &m, double t) { return m.time < t; });
        if (it == m_marks.end())
            return m_written;
        return std::max(it->offset, firstLocked());
    }
    // The span kept, in the same seconds: oldest and newest.
    double oldestTime() const { return timeOf(first()); }
    double newestTime() const
    {
        return std::chrono::duration<double>(Clock::now() - m_started).count();
    }

private:
    using Clock = std::chrono::steady_clock;
    struct Mark
    {
        double time;
        int64_t offset;
    };

    int64_t readAt(uint8_t *data, int64_t size, int64_t at) const
    {
        if (!m_file) {
            memcpy(data, m_memory.data() + at, size_t(size));
            return size;
        }
        return m_file->read(data, size, at);
    }
    int64_t writeAt(const uint8_t *data, int64_t size, int64_t at)
    {
        if (!m_file) {
            memcpy(m_memory.data() + at, data, size_t(size));
            return size;
        }
        return m_file->write(data, size, at);
    }

    // Keeps a little away from the writer, so a read is never overwritten.
    int64_t firstLocked() const
    {
        const int64_t margin = std::min<int64_t>(4 * 1024 * 1024, m_capacity / 8);
        const int64_t first = m_written - m_capacity + margin;
        return std::max<int64_t>(0, first - first % 188);
    }

    void write()
    {
        constexpr int chunk = 188 * 348;
        std::unique_ptr<uint8_t[]> buffer(new uint8_t[chunk]);
        double lastMark = -1;
        while (!m_stop) {
            const int n = m_input->read(buffer.get(), chunk, 100);
            if (n < 0)
                break;
            if (n == 0)
                continue;
            int64_t written;
            {
                std::lock_guard lock(m_mutex);
                written = m_written;
            }
            // Split where the ring wraps.
            int done = 0;
            while (done < n) {
                const int64_t at = (written + done) % m_capacity;
                const int part = int(std::min<int64_t>(n - done, m_capacity - at));
                if (writeAt(buffer.get() + done, part, at) != part)
                    break;
                done += part;
            }
            const double now = std::chrono::duration<double>(Clock::now() - m_started).count();
            std::lock_guard lock(m_mutex);
            if (now - lastMark >= 0.5) {
                m_marks.push_back({now, m_written});
                lastMark = now;
                const int64_t first = firstLocked();
                while (m_marks.size() > 2 && m_marks[1].offset <= first)
                    m_marks.pop_front();
            }
            m_written += done;
            m_changed.notify_all();
        }
    }

    std::shared_ptr<TsSource> m_input;
    int64_t m_capacity;
    std::unique_ptr<RawFile> m_file;
    std::vector<uint8_t> m_memory;
    Clock::time_point m_started;
    std::thread m_writer;
    std::atomic<bool> m_stop{false};

    mutable std::mutex m_mutex;
    std::condition_variable m_changed;
    int64_t m_written = 0;
    int64_t m_read = 0;
    bool m_woken = false;
    std::deque<Mark> m_marks;
};
