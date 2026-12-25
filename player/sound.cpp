// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "sound.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace player {

double now()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void Sound::flush()
{
    std::lock_guard lock(m_mutex);
    m_chunks.clear();
    m_marks.clear();
    m_queued = 0;
}

void Sound::write(std::vector<float> samples, double at)
{
    std::lock_guard lock(m_mutex);
    m_queued += int64_t(samples.size() / 2);
    m_chunks.push_back({std::move(samples), 0, at});
}

double Sound::queued() const
{
    std::lock_guard lock(m_mutex);
    return m_rate ? double(m_queued) / m_rate : 0;
}

double Sound::clock() const
{
    int64_t frame = 0;
    double when = 0;
    bool running = false;
    if (!isOpen() || lost() || !timestamp(frame, when, running))
        return NAN;
    std::lock_guard lock(m_mutex);
    // The last stretch of real sound that began at or before that frame.
    const Mark *mark = nullptr;
    for (const Mark &m : m_marks) {
        if (m.frame > frame)
            break;
        mark = &m;
    }
    if (!mark)
        return NAN;
    const int64_t into = std::min(frame - mark->frame, mark->frames);
    double at = mark->at + double(into) / m_rate;
    // Between timestamps the sound goes on, unless it ran out.
    if (frame - mark->frame < mark->frames && running)
        at += std::max(0.0, now() - when);
    return at;
}

void Sound::fill(float *out, int frames)
{
    std::lock_guard lock(m_mutex);
    int done = 0;
    while (done < frames && !m_chunks.empty()) {
        Chunk &c = m_chunks.front();
        const size_t left = (c.samples.size() - c.used) / 2;
        const int n = int(std::min<size_t>(left, size_t(frames - done)));
        const double at = c.at + double(c.used / 2) / m_rate;
        if (!m_marks.empty() && m_marks.back().frame + m_marks.back().frames == m_played + done
            && std::fabs(m_marks.back().at + double(m_marks.back().frames) / m_rate - at) < 0.002)
            m_marks.back().frames += n;
        else
            m_marks.push_back({m_played + done, n, at});
        memcpy(out + done * 2, c.samples.data() + c.used, size_t(n) * 2 * sizeof(float));
        c.used += size_t(n) * 2;
        done += n;
        m_queued -= n;
        if (c.used >= c.samples.size())
            m_chunks.pop_front();
    }
    if (done < frames)
        memset(out + done * 2, 0, size_t(frames - done) * 2 * sizeof(float));
    const float volume = m_volume;
    if (volume != 1) {
        for (int i = 0; i < done * 2; ++i)
            out[i] *= volume;
    }
    m_played += frames;
    while (m_marks.size() > 64)
        m_marks.pop_front();
}

}
