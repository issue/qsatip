// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The app core for Swift. Only standard C++ types, so Swift's C++ interop can
// use it directly. Everything runs on the main thread.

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

enum Change : int { ServersChanged = 1, ChannelsChanged = 2, StatusChanged = 4 };

// Called on the main thread with the Change flags that are new since the
// last call.
using ChangeHandler = void (*)(void *context, int changes);

// Starts Qt and the core. Call once, on the main thread.
void start(ChangeHandler handler, void *context);

std::vector<Server> servers();
void selectServer(int row);
// An IP address, host:port or the URL of desc.xml.
void addServer(const std::string &address);

// The channels of the current server, without hidden ones.
std::vector<Channel> channels();
void setChannelFilter(const std::string &text);

void play(int channelIndex);
void stop();
void setPaused(bool paused);
Status status();

// The CAMetalLayer the picture is drawn into. Set it before the first play().
void setVideoLayer(void *metalLayer);

}
