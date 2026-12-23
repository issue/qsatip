// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The player the Android app and the desktop app share: FFmpeg reads the
// stream and decodes it (or a decoder of the system does, see
// HardwareVideo), the app's Sound plays the sound and keeps the clock, and
// the app draws the pictures.

#include "sound.h"
#include "source.h"

#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <memory>
#include <string>
#include <thread>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace player {

// Where the player's messages go; stderr unless set.
void setLogger(void (*logger)(const char *message));
void log(const char *format, ...);

// A decoder of the system that draws its pictures itself, such as
// MediaCodec on Android. Used for progressive video only.
class HardwareVideo
{
public:
    enum Result { Done, Again, Failed };
    virtual ~HardwareVideo() = default;
    // Again: no room now.
    virtual Result send(const AVPacket *packet, int64_t us) = 0;
    // A decoded picture, by an id and its time; Again: none yet.
    virtual Result receive(int64_t &id, int64_t &us) = 0;
    // Shows the picture now, or drops it.
    virtual void release(int64_t id, bool render) = 0;
    virtual void flush() = 0;
};

struct AudioTrack
{
    int id;
    // ISO 639-2, empty when the stream doesn't say.
    std::string language;
    // Such as "Dolby Digital 5.1 · Audio description".
    std::string detail;
};

// What the app gives the player. The calls come from the player's threads.
class Host
{
public:
    virtual ~Host() = default;
    virtual std::unique_ptr<Sound> makeSound() = 0;
    // A system decoder for this stream, or null for FFmpeg's.
    virtual std::unique_ptr<HardwareVideo> makeHardwareVideo(const AVStream *) { return nullptr; }
    // Draws a picture decoded by FFmpeg, on the drawing thread.
    virtual void draw(const AVFrame *frame) = 0;
    // The picture's size with its pixel aspect applied.
    virtual void videoSize(int, int) {}
    // The first picture or sound plays: "1920×1080 H.264", or "radio".
    virtual void started(const std::string &) {}
    virtual void ended() {}
    virtual void tracks(const std::vector<AudioTrack> &, int) {}
};

// Converts FFmpeg's pictures for drawing, with the colours the stream uses.
class Converter
{
public:
    ~Converter();
    bool convert(const AVFrame *frame, AVPixelFormat format, uint8_t *bits, int stride);

private:
    SwsContext *m_sws = nullptr;
};

class Session;

// Plays one source after another; what the apps' UI drives.
class Player
{
public:
    explicit Player(Host *host);
    ~Player();

    void play(std::shared_ptr<TsSource> source, std::vector<std::string> languages);
    void stop();
    void setPaused(bool paused);
    void selectAudio(int id);
    void setVolume(float volume);

    // Position, length, at the live edge, ended: on a timeline in seconds, a
    // file from its start, timeshift from the oldest second kept.
    std::array<double, 4> progress() const;
    void seek(double position);
    // Timeshift: back to the live edge.
    void goLive();

private:
    Host *m_host;
    std::unique_ptr<Session> m_session;
    bool m_paused = false;
    float m_volume = 1;
    mutable double m_duration = 0;
};

}
