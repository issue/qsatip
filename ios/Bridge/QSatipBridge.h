// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The app core for Swift. Only standard C++ types, so Swift's C++ interop can
// use it directly. Everything runs on the main thread.

#include <memory>
#include <string>
#include <vector>

namespace qsatip {

struct Server
{
    std::string name;
    std::string host;
    // "2× DVBS2, 1× DVBT"
    std::string tuners;
    bool manual = false;
};

struct Channel
{
    // Stable index into the channel list, for play().
    int index = -1;
    int number = 0;
    std::string name;
    std::string initials;
    bool radio = false;
    bool hd = false;
    bool scrambled = false;
    bool favourite = false;
    bool playable = true;
    // The channel has a service reference, so it can have a guide.
    bool hasGuide = false;
    std::string nowTitle;
    double nowProgress = 0;
    std::string nextTitle;
    // A local file URL, empty when there is no logo.
    std::string logo;
};

struct Status
{
    int currentServer = -1;
    int currentChannel = -1;
    std::string channelName;
    int channelNumber = 0;
    bool loadingChannels = false;
    // A short note, such as "Tuning…" or "No signal".
    std::string message;
    bool streaming = false;
    bool videoRunning = false;
    bool paused = false;
    bool hasSignal = false;
    bool locked = false;
    int signalLevel = 0;
    int signalQuality = 0;
    double bitrate = 0;
    std::string nowTitle;
    std::string nowTime;
    double nowProgress = 0;
    std::string nextTitle;
    std::string nextTime;
};

struct GuideEvent
{
    int channelIndex = -1;
    std::string channelName;
    std::string title;
    std::string shortText;
    std::string longText;
    // "Today", "Tomorrow" or the date.
    std::string day;
    // "20:15–21:45"
    std::string timeText;
    int minutes = 0;
    std::string genre;
    int age = 0;
    bool running = false;
    // 0..1 while it runs, else -1.
    double progress = -1;
    double startMs = 0;
    double endMs = 0;
};

struct GuideUpdate
{
    bool running = false;
    double progress = 0;
    std::string status;
};

enum Change : int { ServersChanged = 1, ChannelsChanged = 2, StatusChanged = 4, GuideChanged = 8 };

// Called on the main thread with the Change flags that are new since the
// last call.
using ChangeHandler = void (*)(void *context, int changes);

// Starts Qt and the core. Call once, on the main thread.
void start(ChangeHandler handler, void *context);

std::vector<Server> servers();
void selectServer(int row);
// An IP address, host:port or the URL of desc.xml.
void addServer(const std::string &address);
// Merges the server's own channel list into the saved one.
void importServerList();
// How RTSP channels are received: 0 RTP over UDP, 1 RTP over TCP, 2 HTTP.
// Applies from the next channel.
int transport();
void setTransport(int transport);

// The channels of the current server, without hidden ones.
std::vector<Channel> channels();
void setChannelFilter(const std::string &text);

// From now on, for two weeks.
std::vector<GuideEvent> guideEvents(int channelIndex);
// Title or text containing the words, on any channel of the list.
std::vector<GuideEvent> searchGuide(const std::string &text);
// Visits every transponder and collects the guide. Stops playback.
void updateGuide();
void cancelGuideUpdate();
GuideUpdate guideUpdate();

void play(int channelIndex);
void stop();
void setPaused(bool paused);
Status status();

// The stream that plays, for the app's own player. Copies share one buffer.
class Stream
{
public:
    bool valid() const { return bool(m_buffer); }
    // Waits up to timeoutMs for data. Returns the bytes read, 0 when none came.
    int read(char *data, int size, int timeoutMs) const;
    // Makes a waiting read() return.
    void wake() const;

private:
    friend Stream currentStream();
    std::shared_ptr<void> m_buffer;
};

// Called on the main thread whenever a stream starts, after a zap or a
// reconnect too. The player then starts over with currentStream().
using StreamHandler = void (*)(void *context);
void setStreamHandler(StreamHandler handler, void *context);
Stream currentStream();

// Teletext subtitles, from the data of a teletext stream.
class TeletextSubtitles
{
public:
    struct Line
    {
        std::string text;
        int colour = 7; // teletext colour: 0 black, 1 red ... 7 white
    };

    TeletextSubtitles();
    // One PES payload from the data_identifier on.
    void feed(const unsigned char *data, int size);
    // What the page shows now, top to bottom; empty when nothing.
    std::vector<Line> lines(int page) const;

private:
    std::shared_ptr<void> m_decoder;
};

// From the player: the picture shows. info is like "720×576 MPEG-2".
void videoStarted(const std::string &info);

}
