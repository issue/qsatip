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
#include <libavutil/hwcontext.h>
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

struct SubtitleTrack
{
    // For selectSubtitles(): the stream, and for teletext the page.
    int id;
    // ISO 639-2 as the stream gives it, empty when it doesn't say.
    std::string language;
    bool hearingImpaired;
    // Teletext page, such as 0x777; 0 for DVB subtitles.
    int page;
};

// A line of teletext subtitles; colour as teletext numbers them, 1 red to
// 7 white.
struct TextLine
{
    std::string text;
    int colour;
};

// A subtitle to show: a bitmap the size of the picture (DVB), lines of text
// (teletext), or neither, which clears what is shown.
struct Subtitle
{
    int width = 0;
    int height = 0;
    // Premultiplied ARGB, width × height.
    std::vector<uint32_t> pixels;
    std::vector<TextLine> lines;
};

// Teletext decoding, which the apps have in their core.
class TeletextReader
{
public:
    virtual ~TeletextReader() = default;
    // One PES payload, from the data_identifier on.
    virtual void feed(const uint8_t *data, int size) = 0;
    // What the page shows now, top to bottom.
    virtual std::vector<TextLine> lines(int page) const = 0;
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
    // draw() takes frames of Options::hardware as they are, such as
    // VideoToolbox's pixel buffers, when they need no deinterlacing.
    virtual bool drawsHardwareFrames() const { return false; }
    // The picture's size with its pixel aspect applied.
    virtual void videoSize(int, int) {}
    // The first picture or sound plays: "1920×1080 H.264", or "radio".
    virtual void started(const std::string &) {}
    virtual void ended() {}
    // Nothing could be played.
    virtual void failed(const std::string &) {}
    virtual void tracks(const std::vector<AudioTrack> &, int) {}
    // Teletext subtitles need this.
    virtual std::unique_ptr<TeletextReader> makeTeletext() { return nullptr; }
    // The subtitle tracks, and the one shown (-1 for none).
    virtual void subtitleTracks(const std::vector<SubtitleTrack> &, int) {}
    // Shows a subtitle, on the drawing thread at its time.
    virtual void subtitle(const Subtitle &) {}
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

enum class Deinterlace { Auto, Always, Never };

struct Options
{
    // Sound languages in order of preference, ISO 639-2/T.
    std::vector<std::string> languages;
    // A decoder of the system through FFmpeg, for video HardwareVideo
    // doesn't take; AV_HWDEVICE_TYPE_NONE for software only.
    AVHWDeviceType hardware = AV_HWDEVICE_TYPE_NONE;
    // Subtitles shown from the start, ISO 639-2/T; empty for none.
    std::string subtitleLanguage;
};

// Plays one source after another; what the apps' UI drives.
class Player
{
public:
    explicit Player(Host *host);
    ~Player();

    void play(std::shared_ptr<TsSource> source, Options options);
    void stop();
    void setPaused(bool paused);
    void selectAudio(int id);
    // -1 turns them off.
    void selectSubtitles(int id);
    void setVolume(float volume);
    void setDeinterlace(Deinterlace mode);
    // The next sound comes from a new Sound of the host, as after a change
    // of the output device.
    void renewSound();
    // Off while nothing shows the picture, as in the background: only the
    // sound plays. Kept for the next play().
    void setVideo(bool on);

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
    Deinterlace m_deinterlace = Deinterlace::Auto;
    bool m_video = true;
    mutable double m_duration = 0;
};

}
