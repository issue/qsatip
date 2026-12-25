// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>

namespace player {

// Seconds on a steady clock, the one sound timestamps are given in.
double now();

// Stereo float sound for a device the app opens. Knows which stream time is
// heard, which is the clock while there is sound. A subclass opens the
// device, calls fill() from its callback and says how far it has played.
class Sound
{
public:
    virtual ~Sound() = default;

    // Sets rate() to what the device took.
    virtual bool open(int rate) = 0;
    virtual void close() = 0;
    virtual bool isOpen() const = 0;
    // The device is gone, such as unplugged headphones, and plays no more.
    virtual bool lost() const { return false; }
    virtual void start() = 0;
    virtual void pause() = 0;

    int rate() const { return m_rate; }
    // 0 to 1.
    void setVolume(float volume) { m_volume = volume; }

    void flush();
    void write(std::vector<float> samples, double at);
    // Seconds queued and not yet played.
    double queued() const;
    // The stream time heard now; NAN when unknown.
    double clock() const;

protected:
    // The device frame heard at `when` (on now()'s clock), and whether the
    // device is still running.
    virtual bool timestamp(int64_t &frame, double &when, bool &running) const = 0;
    // Fills the device's buffer with the next frames, silence when none.
    void fill(float *out, int frames);

    int m_rate = 0;

private:
    struct Chunk
    {
        std::vector<float> samples;
        size_t used;
        double at;
    };
    // Device frame `frame` and the `frames` after it played sound from `at` on.
    struct Mark
    {
        int64_t frame;
        int64_t frames;
        double at;
    };

    mutable std::mutex m_mutex;
    std::deque<Chunk> m_chunks;
    std::deque<Mark> m_marks;
    int64_t m_queued = 0;
    int64_t m_played = 0;
    std::atomic<float> m_volume{1};
};

}
