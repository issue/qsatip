// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The app core for the iOS and Android apps. Only standard C++ types, so
// Swift's C++ interop can use it directly, and JNI with little code. Every
// call runs on Qt's thread: the main thread on iOS, a thread of its own on
// Android. Stream and TeletextSubtitles work on any thread.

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
    // Position in channels(), for moveChannel().
    int row = -1;
    int number = 0;
    std::string name;
    std::string initials;
    bool radio = false;
    bool hd = false;
    bool scrambled = false;
    bool favourite = false;
    // The favourites lists that hold it, from 0.
    std::vector<int> favouriteLists;
    // Only listed while editing.
    bool hidden = false;
    // Renamed by the user; originalName is the server's name.
    bool renamed = false;
    std::string originalName;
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
    // Playing, but no data comes: the picture stands still.
    bool dataMissing = false;
    // Packets keep getting lost, and useHttp() may help.
    bool packetLoss = false;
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
    // The channel that plays is being recorded.
    bool recordingCurrent = false;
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

struct RecordingItem
{
    std::string id;
    std::string channelName;
    std::string title;
    std::string description;
    // Without padding, in milliseconds since 1970.
    double startMs = 0;
    double endMs = 0;
    // "scheduled", "recording", "done", "failed" or "missed"
    std::string state;
    std::string file;
    // With its further parts, those that are there.
    std::vector<std::string> files;
    std::string error;
    double bytes = 0;
    // Recording, but no data yet (waiting for a tuner or the signal).
    bool waiting = false;
};

// What an app has to stay awake for.
struct RecordingPlan
{
    // The titles of the running recordings.
    std::vector<std::string> running;
    // When the next planned one begins, with its padding; 0 without one.
    double nextMs = 0;
};

// Channel logos from the tv-logos collection, off by default.
struct LogoState
{
    bool enabled = false;
    // The file list of the collection is loaded.
    bool ready = false;
    int count = 0;
    // What it does or what went wrong, empty when all is well.
    std::string status;
    // Chosen by hand, "de"; empty for automatic.
    std::string country;
    // What automatic stands for now, with its name.
    std::string automaticCountry;
    std::string automaticCountryName;
};

struct LogoCountry
{
    std::string code;
    std::string name;
};

struct LogoChoice
{
    // In the collection, "countries/germany/zdf-de.png"; for setChannelLogo().
    std::string path;
    // On GitHub, for a preview.
    std::string url;
    std::string country;
};

struct GuideUpdate
{
    bool running = false;
    double progress = 0;
    std::string status;
};

// The channel search on the current server.
struct ScanState
{
    // What the server's tuners can do: "dvbt", "dvbc", "dvbs".
    std::vector<std::string> systems;
    bool running = false;
    bool detecting = false;
    // A search ended with channels to save or discard.
    bool hasResult = false;
    double progress = 0;
    std::string status;
    int tvCount = 0;
    int radioCount = 0;
    int transponderCount = 0;
    // Names of the channels found so far.
    std::vector<std::string> found;
    bool locked = false;
    // In percent. Both 0 without a report from the server.
    int signalLevel = 0;
    int signalQuality = 0;
};

// A country ("de", "Germany") or a region (its table file and name).
// Pointing a dish: how well one transponder comes in.
struct FinderState
{
    bool running = false;
    // Trying which satellite it is.
    bool checking = false;
    double checkProgress = 0;
    // "waiting", "nothing", "signal", "found", "past", "checking", "checked" or "other"
    std::string phase;
    // What it means and what to do.
    std::string title;
    std::string text;
    // "Astra 19.2°E", "11494 MHz, horizontal"
    std::string satellite;
    std::string transponder;
    int input = 1;
    // In percent. Level and quality are both 0 without a report from the server.
    int level = 0;
    int quality = 0;
    int best = 0;
};

struct ScanChoice
{
    std::string value;
    std::string name;
};

struct SatellitePosition
{
    // In tenths of a degree, east positive.
    int orbital = 0;
    std::string name;
    // "Astra 1KR/1L/1M/1N"
    std::string satellites;
};

// What an input (src) of the server receives.
struct AntennaInput
{
    bool used = false;
    int orbital = 0;
};

struct ScanOptions
{
    std::string system;
    // dvbt and dvbc: a table file from scanRegions(); empty for a band scan
    // (dvbt) or a search from frequency (dvbc).
    std::string region;
    bool vhf = false;
    // dvbc without region, and dvbs with a transponder of one's own (MHz).
    double frequency = 0;
    int symbolRate = 0;
    std::string modulation;
    // dvbs: the input, from 1.
    int src = 1;
    // "h" or "v"
    std::string polarization;
};

enum Change : int { ServersChanged = 1, ChannelsChanged = 2, StatusChanged = 4, GuideChanged = 8, ScanChanged = 16,
                    RecordingsChanged = 32, LogosChanged = 64, FinderChanged = 128 };

// Called on Qt's thread with the Change flags that are new since the
// last call.
using ChangeHandler = void (*)(void *context, int changes);

// Starts Qt and the core. Call once, on the thread Qt is to run on.
void start(ChangeHandler handler, void *context);

// The texts changed: everything is to be read again.
void languageChanged();
// Times with 24 hours or AM and PM, whatever the language does.
void setClock24(bool on);

std::vector<Server> servers();
void selectServer(int row);
// An IP address, host:port or the URL of desc.xml.
void addServer(const std::string &address);
// The addresses added by hand, as they were given.
std::vector<std::string> manualServers();
// The server goes from the list, unless discovery still finds it.
void removeManualServer(const std::string &address);
// Merges the server's own channel list into the saved one.
void importServerList();
// Whether to ask for the channel order before importServerList().
bool askForOrder();
// The order after loading the server's list again: 0 not chosen yet,
// 1 the user's, 2 the server's.
int channelOrder();
void setChannelOrder(int order);
// How RTSP channels are received: 0 RTP over UDP, 1 RTP over TCP, 2 HTTP.
// Applies from the next channel.
int transport();
void setTransport(int transport);
// Changes to HTTP and starts the channel again.
void useHttp();

// The channels of the current server in the current view; hidden ones
// only while editing.
std::vector<Channel> channels();
void setChannelFilter(const std::string &text);
// The playable channels with text in their name, whatever the view.
std::vector<Channel> searchChannels(const std::string &text);

// "All channels", "TV", "Radio", then the favourites lists.
std::vector<std::string> channelViews();
int channelView();
void setChannelView(int view);
// The first view that is a favourites list.
constexpr int FirstFavouriteView = 3;
// Editing lists hidden channels too and allows moving them.
void setEditing(bool editing);
// Moving works in "All channels" and in favourites lists, without a search.
bool canReorder();
// to is the row the channel ends up in.
void moveChannel(int fromRow, int toRow);
void renameChannel(int channelIndex, const std::string &name);
void setChannelHidden(int channelIndex, bool hidden);
void removeChannel(int channelIndex);
void sortChannelsByName();
void sortChannelsByNumber();
void setFavourite(int channelIndex, int list, bool favourite);
// Returns the view of the new list.
int addFavouriteList(const std::string &name);
void renameFavouriteList(int list, const std::string &name);
void removeFavouriteList(int list);

// From now on, for two weeks.
std::vector<GuideEvent> guideEvents(int channelIndex);
// Title or text containing the words, on any channel of the list.
std::vector<GuideEvent> searchGuide(const std::string &text);
// Visits every transponder and collects the guide. Stops playback.
void updateGuide();
void cancelGuideUpdate();
GuideUpdate guideUpdate();

ScanState scanState();
std::vector<ScanChoice> scanCountries(const std::string &system);
std::vector<ScanChoice> scanRegions(const std::string &system, const std::string &country);
// The country of the system language, if the tables have it.
std::string scanDefaultCountry(const std::string &system);
// Stops playback, because the search needs the tuner. False when it can't start.
bool startScan(const ScanOptions &options);
void cancelScan();
// Merges the result into the channel list, keeping order, names and favourites.
void saveScan();
void discardScan();

// From the tuning tables, east to west.
std::vector<SatellitePosition> satellitePositions();
std::string positionName(int orbital);
std::vector<AntennaInput> antenna();
void setAntenna(int src, AntennaInput input);
void setInputCount(int count);
// Tries each input; what is found goes into the antenna setup.
bool detectSatellites();

FinderState finderState();
// The transponders of a satellite, the ones likely to be on air first.
std::vector<std::string> finderTransponders(int orbital);
// transponder is a place in that list. Stops playback, because it needs a
// tuner. False when it can't start.
bool startFinder(int input, int orbital, int transponder);
void stopFinder();
// Lets go of the tuner while the app is in the background.
void pauseFinder(bool paused);
void resetFinderBest();
// Tries the known satellites, which takes up to a minute.
void checkSatellite();

// Running first, then planned by time, then the finished ones newest first.
std::vector<RecordingItem> recordings();
// Records the channel that plays until its programme ends, or stops that.
void toggleRecording();
// Plans a guide event; false when it ended or is planned already.
bool recordEvent(const GuideEvent &event);
bool isPlanned(int channelIndex, double startMs);
void stopRecording(const std::string &id);
void removeRecording(const std::string &id, bool deleteFile);
// file is a complete copy, which joins the list.
bool recordingCopied(const std::string &id, const std::string &file);
// file is a complete copy, which takes the recording's place.
bool recordingMoved(const std::string &id, const std::string &file);
bool renameRecording(const std::string &id, const std::string &name);
void retryRecording(const std::string &id);
RecordingPlan recordingPlan();
// Where new recordings go.
std::string recordingFolder();
void setRecordingFolder(const std::string &folder);
// Minutes added before and after a planned programme.
int recordingPadBefore();
int recordingPadAfter();
void setRecordingPadding(int before, int after);

LogoState logoState();
void setLogosEnabled(bool enabled);
// The countries with logos, by name; "" for automatic.
std::vector<LogoCountry> logoCountries();
void setLogoCountry(const std::string &code);
// Drops the downloaded logos and loads the file list again.
void reloadLogos();
// Good matches for the channel first; searchLogos() looks through all.
std::vector<LogoChoice> logoCandidates(int channelIndex);
std::vector<LogoChoice> searchLogos(const std::string &text);
// "" for automatic, "none" for no logo, or a path from a LogoChoice.
std::string channelLogo(int channelIndex);
void setChannelLogo(int channelIndex, const std::string &path);

// The last lines of the log, for bug reports. The detailed log adds the
// debug output of the core; it is off unless switched on, and saved.
std::string logText();
void clearLog();
bool detailedLog();
void setDetailedLog(bool on);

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

// Called on Qt's thread whenever a stream starts, after a zap or a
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
// A message of the player, into the app's log.
void playerLog(const std::string &message);

}
