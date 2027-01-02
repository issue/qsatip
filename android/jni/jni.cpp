// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later

// The JNI side of the Android app. Qt and the core run on a thread of their
// own, as the app's main thread belongs to Android. Kotlin calls the bridge
// by name with JSON arguments and gets JSON back; each call waits for Qt's
// thread. Only the stream is read directly, from the player's thread.

#include "QSatipBridge.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMetaObject>
#include <QTranslator>

#include <jni.h>

#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace qsatip;

namespace {

JavaVM *javaVm = nullptr;
jclass coreClass = nullptr;
jmethodID onChangedMethod = nullptr;
jmethodID onStreamMethod = nullptr;

JNIEnv *qtEnv()
{
    JNIEnv *env = nullptr;
    if (javaVm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6) != JNI_OK)
        javaVm->AttachCurrentThread(&env, nullptr);
    return env;
}

// On Qt's thread, which stays attached to the VM.
void changed(void *, int what)
{
    qtEnv()->CallStaticVoidMethod(coreClass, onChangedMethod, jint(what));
}

void streamStarted(void *)
{
    qtEnv()->CallStaticVoidMethod(coreClass, onStreamMethod);
}

std::string fromJava(JNIEnv *env, jstring s)
{
    const char *chars = env->GetStringUTFChars(s, nullptr);
    std::string result(chars);
    env->ReleaseStringUTFChars(s, chars);
    return result;
}

QString q(const std::string &s)
{
    return QString::fromStdString(s);
}

std::string s(const QJsonValue &v)
{
    return v.toString().toStdString();
}

// --- To and from JSON ---

QJsonArray strings(const std::vector<std::string> &list)
{
    QJsonArray a;
    for (const std::string &item : list)
        a.append(q(item));
    return a;
}

QJsonObject json(const Server &v)
{
    return {{"name", q(v.name)}, {"host", q(v.host)}, {"tuners", q(v.tuners)}, {"manual", v.manual}};
}

QJsonObject json(const Channel &v)
{
    QJsonArray lists;
    for (int l : v.favouriteLists)
        lists.append(l);
    return {{"index", v.index},
            {"row", v.row},
            {"number", v.number},
            {"name", q(v.name)},
            {"initials", q(v.initials)},
            {"radio", v.radio},
            {"hd", v.hd},
            {"scrambled", v.scrambled},
            {"favourite", v.favourite},
            {"favouriteLists", lists},
            {"hidden", v.hidden},
            {"renamed", v.renamed},
            {"originalName", q(v.originalName)},
            {"playable", v.playable},
            {"hasGuide", v.hasGuide},
            {"nowTitle", q(v.nowTitle)},
            {"nowProgress", v.nowProgress},
            {"nextTitle", q(v.nextTitle)},
            {"logo", q(v.logo)}};
}

QJsonObject json(const Status &v)
{
    return {{"currentServer", v.currentServer},
            {"currentChannel", v.currentChannel},
            {"channelName", q(v.channelName)},
            {"channelNumber", v.channelNumber},
            {"loadingChannels", v.loadingChannels},
            {"message", q(v.message)},
            {"streaming", v.streaming},
            {"dataMissing", v.dataMissing},
            {"packetLoss", v.packetLoss},
            {"videoRunning", v.videoRunning},
            {"paused", v.paused},
            {"hasSignal", v.hasSignal},
            {"locked", v.locked},
            {"signalLevel", v.signalLevel},
            {"signalQuality", v.signalQuality},
            {"bitrate", v.bitrate},
            {"nowTitle", q(v.nowTitle)},
            {"nowTime", q(v.nowTime)},
            {"nowProgress", v.nowProgress},
            {"nextTitle", q(v.nextTitle)},
            {"nextTime", q(v.nextTime)},
            {"recordingCurrent", v.recordingCurrent}};
}

QJsonObject json(const GuideEvent &v)
{
    return {{"channelIndex", v.channelIndex},
            {"channelName", q(v.channelName)},
            {"title", q(v.title)},
            {"shortText", q(v.shortText)},
            {"longText", q(v.longText)},
            {"day", q(v.day)},
            {"timeText", q(v.timeText)},
            {"minutes", v.minutes},
            {"genre", q(v.genre)},
            {"age", v.age},
            {"running", v.running},
            {"progress", v.progress},
            {"startMs", v.startMs},
            {"endMs", v.endMs}};
}

GuideEvent guideEvent(const QJsonObject &o)
{
    GuideEvent v;
    v.channelIndex = o["channelIndex"].toInt(-1);
    v.channelName = s(o["channelName"]);
    v.title = s(o["title"]);
    v.shortText = s(o["shortText"]);
    v.longText = s(o["longText"]);
    v.day = s(o["day"]);
    v.timeText = s(o["timeText"]);
    v.minutes = o["minutes"].toInt();
    v.genre = s(o["genre"]);
    v.age = o["age"].toInt();
    v.running = o["running"].toBool();
    v.progress = o["progress"].toDouble(-1);
    v.startMs = o["startMs"].toDouble();
    v.endMs = o["endMs"].toDouble();
    return v;
}

QJsonObject json(const RecordingItem &v)
{
    return {{"id", q(v.id)},
            {"channelName", q(v.channelName)},
            {"title", q(v.title)},
            {"description", q(v.description)},
            {"startMs", v.startMs},
            {"endMs", v.endMs},
            {"state", q(v.state)},
            {"file", q(v.file)},
            {"files", strings(v.files)},
            {"error", q(v.error)},
            {"bytes", v.bytes},
            {"waiting", v.waiting}};
}

QJsonObject json(const LogoState &v)
{
    return {{"enabled", v.enabled},
            {"ready", v.ready},
            {"count", v.count},
            {"status", q(v.status)},
            {"country", q(v.country)},
            {"automaticCountry", q(v.automaticCountry)},
            {"automaticCountryName", q(v.automaticCountryName)}};
}

QJsonObject json(const LogoCountry &v)
{
    return {{"code", q(v.code)}, {"name", q(v.name)}};
}

QJsonObject json(const LogoChoice &v)
{
    return {{"path", q(v.path)}, {"url", q(v.url)}, {"country", q(v.country)}};
}

QJsonObject json(const GuideUpdate &v)
{
    return {{"running", v.running}, {"progress", v.progress}, {"status", q(v.status)}};
}

QJsonObject json(const ScanState &v)
{
    return {{"systems", strings(v.systems)},
            {"running", v.running},
            {"detecting", v.detecting},
            {"hasResult", v.hasResult},
            {"progress", v.progress},
            {"status", q(v.status)},
            {"tvCount", v.tvCount},
            {"radioCount", v.radioCount},
            {"transponderCount", v.transponderCount},
            {"found", strings(v.found)},
            {"locked", v.locked},
            {"signalLevel", v.signalLevel},
            {"signalQuality", v.signalQuality}};
}

QJsonObject json(const FinderState &v)
{
    return {{"running", v.running},
            {"checking", v.checking},
            {"checkProgress", v.checkProgress},
            {"phase", q(v.phase)},
            {"title", q(v.title)},
            {"text", q(v.text)},
            {"satellite", q(v.satellite)},
            {"transponder", q(v.transponder)},
            {"input", v.input},
            {"level", v.level},
            {"quality", v.quality},
            {"best", v.best}};
}

QJsonObject json(const ScanChoice &v)
{
    return {{"value", q(v.value)}, {"name", q(v.name)}};
}

QJsonObject json(const SatellitePosition &v)
{
    return {{"orbital", v.orbital}, {"name", q(v.name)}, {"satellites", q(v.satellites)}};
}

QJsonObject json(const AntennaInput &v)
{
    return {{"used", v.used}, {"orbital", v.orbital}};
}

template<typename T>
QJsonArray array(const std::vector<T> &list)
{
    QJsonArray a;
    for (const T &item : list)
        a.append(json(item));
    return a;
}

ScanOptions scanOptions(const QJsonObject &o)
{
    ScanOptions v;
    v.system = s(o["system"]);
    v.region = s(o["region"]);
    v.vhf = o["vhf"].toBool();
    v.frequency = o["frequency"].toDouble();
    v.symbolRate = o["symbolRate"].toInt();
    v.modulation = s(o["modulation"]);
    v.src = o["src"].toInt(1);
    v.polarization = s(o["polarization"]);
    return v;
}

// --- Calls by name ---

using Args = QJsonArray;
using Call = std::function<QJsonValue(const Args &)>;

int i(const Args &a, int n) { return a.at(n).toInt(); }
bool b(const Args &a, int n) { return a.at(n).toBool(); }
double d(const Args &a, int n) { return a.at(n).toDouble(); }
std::string str(const Args &a, int n) { return s(a.at(n)); }

// English has no file, so then none is installed.
void loadTranslation(const QLocale &locale)
{
    static QTranslator translator;
    QCoreApplication::removeTranslator(&translator);
    if (translator.load(locale, QStringLiteral("qsatip"), QStringLiteral("_"), QStringLiteral(":/i18n")))
        QCoreApplication::installTranslator(&translator);
}

void setLanguage(const QString &tag)
{
    const QLocale locale(tag);
    if (locale == QLocale())
        return;
    QLocale::setDefault(locale);
    loadTranslation(locale);
    languageChanged();
}

// For calls that return nothing.
template<typename F>
Call none(F f)
{
    return [f](const Args &a) {
        f(a);
        return QJsonValue();
    };
}

const QHash<QString, Call> &calls()
{
    static const QHash<QString, Call> table{
        // Servers
        {"servers", [](const Args &) { return array(servers()); }},
        {"setLanguage", none([](const Args &a) { setLanguage(q(str(a, 0))); })},
        {"setClock24", none([](const Args &a) { setClock24(b(a, 0)); })},
        {"selectServer", none([](const Args &a) { selectServer(i(a, 0)); })},
        {"addServer", none([](const Args &a) { addServer(str(a, 0)); })},
        {"manualServers", [](const Args &) { return QJsonValue(strings(manualServers())); }},
        {"removeManualServer", none([](const Args &a) { removeManualServer(str(a, 0)); })},
        {"importServerList", none([](const Args &) { importServerList(); })},
        {"askForOrder", [](const Args &) { return QJsonValue(askForOrder()); }},
        {"channelOrder", [](const Args &) { return QJsonValue(channelOrder()); }},
        {"setChannelOrder", none([](const Args &a) { setChannelOrder(i(a, 0)); })},
        {"transport", [](const Args &) { return QJsonValue(transport()); }},
        {"setTransport", none([](const Args &a) { setTransport(i(a, 0)); })},
        {"useHttp", none([](const Args &) { useHttp(); })},
        // Channels
        {"channels", [](const Args &) { return array(channels()); }},
        {"setChannelFilter", none([](const Args &a) { setChannelFilter(str(a, 0)); })},
        {"searchChannels", [](const Args &a) { return array(searchChannels(str(a, 0))); }},
        {"channelViews", [](const Args &) { return strings(channelViews()); }},
        {"channelView", [](const Args &) { return QJsonValue(channelView()); }},
        {"setChannelView", none([](const Args &a) { setChannelView(i(a, 0)); })},
        {"setEditing", none([](const Args &a) { setEditing(b(a, 0)); })},
        {"canReorder", [](const Args &) { return QJsonValue(canReorder()); }},
        {"moveChannel", none([](const Args &a) { moveChannel(i(a, 0), i(a, 1)); })},
        {"renameChannel", none([](const Args &a) { renameChannel(i(a, 0), str(a, 1)); })},
        {"setChannelHidden", none([](const Args &a) { setChannelHidden(i(a, 0), b(a, 1)); })},
        {"removeChannel", none([](const Args &a) { removeChannel(i(a, 0)); })},
        {"sortChannelsByName", none([](const Args &) { sortChannelsByName(); })},
        {"sortChannelsByNumber", none([](const Args &) { sortChannelsByNumber(); })},
        {"setFavourite", none([](const Args &a) { setFavourite(i(a, 0), i(a, 1), b(a, 2)); })},
        {"addFavouriteList", [](const Args &a) { return QJsonValue(addFavouriteList(str(a, 0))); }},
        {"renameFavouriteList", none([](const Args &a) { renameFavouriteList(i(a, 0), str(a, 1)); })},
        {"removeFavouriteList", none([](const Args &a) { removeFavouriteList(i(a, 0)); })},
        // Guide
        {"guideEvents", [](const Args &a) { return array(guideEvents(i(a, 0))); }},
        {"searchGuide", [](const Args &a) { return array(searchGuide(str(a, 0))); }},
        {"updateGuide", none([](const Args &) { updateGuide(); })},
        {"cancelGuideUpdate", none([](const Args &) { cancelGuideUpdate(); })},
        {"guideUpdate", [](const Args &) { return QJsonValue(json(guideUpdate())); }},
        // Channel search and antenna
        {"scanState", [](const Args &) { return QJsonValue(json(scanState())); }},
        {"scanCountries", [](const Args &a) { return array(scanCountries(str(a, 0))); }},
        {"scanRegions", [](const Args &a) { return array(scanRegions(str(a, 0), str(a, 1))); }},
        {"scanDefaultCountry", [](const Args &a) { return QJsonValue(q(scanDefaultCountry(str(a, 0)))); }},
        {"startScan", [](const Args &a) { return QJsonValue(startScan(scanOptions(a.at(0).toObject()))); }},
        {"cancelScan", none([](const Args &) { cancelScan(); })},
        {"saveScan", none([](const Args &) { saveScan(); })},
        {"discardScan", none([](const Args &) { discardScan(); })},
        {"satellitePositions", [](const Args &) { return array(satellitePositions()); }},
        {"positionName", [](const Args &a) { return QJsonValue(q(positionName(i(a, 0)))); }},
        {"antenna", [](const Args &) { return array(antenna()); }},
        {"setAntenna", none([](const Args &a) {
             const QJsonObject o = a.at(1).toObject();
             setAntenna(i(a, 0), AntennaInput{o["used"].toBool(), o["orbital"].toInt()});
         })},
        {"setInputCount", none([](const Args &a) { setInputCount(i(a, 0)); })},
        {"detectSatellites", [](const Args &) { return QJsonValue(detectSatellites()); }},
        // Signal finder
        {"finderState", [](const Args &) { return QJsonValue(json(finderState())); }},
        {"finderTransponders", [](const Args &a) { return QJsonValue(strings(finderTransponders(i(a, 0)))); }},
        {"startFinder", [](const Args &a) { return QJsonValue(startFinder(i(a, 0), i(a, 1), i(a, 2))); }},
        {"stopFinder", none([](const Args &) { stopFinder(); })},
        {"pauseFinder", none([](const Args &a) { pauseFinder(a.at(0).toBool()); })},
        {"resetFinderBest", none([](const Args &) { resetFinderBest(); })},
        {"checkSatellite", none([](const Args &) { checkSatellite(); })},
        // Recordings
        {"recordings", [](const Args &) { return array(recordings()); }},
        {"toggleRecording", none([](const Args &) { toggleRecording(); })},
        {"recordEvent", [](const Args &a) { return QJsonValue(recordEvent(guideEvent(a.at(0).toObject()))); }},
        {"isPlanned", [](const Args &a) { return QJsonValue(isPlanned(i(a, 0), d(a, 1))); }},
        {"stopRecording", none([](const Args &a) { stopRecording(str(a, 0)); })},
        {"removeRecording", none([](const Args &a) { removeRecording(str(a, 0), b(a, 1)); })},
        {"recordingCopied", [](const Args &a) { return QJsonValue(recordingCopied(str(a, 0), str(a, 1))); }},
        {"recordingMoved", [](const Args &a) { return QJsonValue(recordingMoved(str(a, 0), str(a, 1))); }},
        {"renameRecording", [](const Args &a) { return QJsonValue(renameRecording(str(a, 0), str(a, 1))); }},
        {"retryRecording", none([](const Args &a) { retryRecording(str(a, 0)); })},
        {"recordingPlan", [](const Args &) {
             const RecordingPlan plan = recordingPlan();
             return QJsonValue(QJsonObject{{"running", strings(plan.running)}, {"nextMs", plan.nextMs}});
         }},
        {"recordingFolder", [](const Args &) { return QJsonValue(q(recordingFolder())); }},
        {"setRecordingFolder", none([](const Args &a) { setRecordingFolder(str(a, 0)); })},
        {"recordingPadBefore", [](const Args &) { return QJsonValue(recordingPadBefore()); }},
        {"recordingPadAfter", [](const Args &) { return QJsonValue(recordingPadAfter()); }},
        {"setRecordingPadding", none([](const Args &a) { setRecordingPadding(i(a, 0), i(a, 1)); })},
        // Logos
        {"logoState", [](const Args &) { return QJsonValue(json(logoState())); }},
        {"setLogosEnabled", none([](const Args &a) { setLogosEnabled(b(a, 0)); })},
        {"logoCountries", [](const Args &) { return array(logoCountries()); }},
        {"setLogoCountry", none([](const Args &a) { setLogoCountry(str(a, 0)); })},
        {"reloadLogos", none([](const Args &) { reloadLogos(); })},
        {"logoCandidates", [](const Args &a) { return array(logoCandidates(i(a, 0))); }},
        {"searchLogos", [](const Args &a) { return array(searchLogos(str(a, 0))); }},
        {"channelLogo", [](const Args &a) { return QJsonValue(q(channelLogo(i(a, 0)))); }},
        {"setChannelLogo", none([](const Args &a) { setChannelLogo(i(a, 0), str(a, 1)); })},
        // Log
        {"logText", [](const Args &) { return QJsonValue(q(logText())); }},
        {"clearLog", none([](const Args &) { clearLog(); })},
        {"detailedLog", [](const Args &) { return QJsonValue(detailedLog()); }},
        {"setDetailedLog", none([](const Args &a) { setDetailedLog(b(a, 0)); })},
        // Playback
        {"play", none([](const Args &a) { play(i(a, 0)); })},
        {"stop", none([](const Args &) { stop(); })},
        {"setPaused", none([](const Args &a) { setPaused(b(a, 0)); })},
        {"status", [](const Args &) { return QJsonValue(json(status())); }},
        {"videoStarted", none([](const Args &a) { videoStarted(str(a, 0)); })},
    };
    return table;
}

}

// For the player: the stream that plays now.
qsatip::Stream openCurrentStream()
{
    qsatip::Stream stream;
    QMetaObject::invokeMethod(qApp, [&] { stream = qsatip::currentStream(); }, Qt::BlockingQueuedConnection);
    return stream;
}

extern "C" {

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_Core_nativeStart(JNIEnv *env, jclass cls, jstring pluginDir,
                                                                              jstring language)
{
    if (coreClass)
        return;
    env->GetJavaVM(&javaVm);
    coreClass = static_cast<jclass>(env->NewGlobalRef(cls));
    onChangedMethod = env->GetStaticMethodID(cls, "onChanged", "(I)V");
    onStreamMethod = env->GetStaticMethodID(cls, "onStream", "()V");
    qputenv("QT_PLUGIN_PATH", QByteArray::fromStdString(fromJava(env, pluginDir)));
    const QLocale locale(q(fromJava(env, language)));

    std::mutex mutex;
    std::condition_variable started;
    bool ready = false;
    std::thread([&] {
        QLocale::setDefault(locale);
        start(changed, nullptr);
        loadTranslation(locale);
        setStreamHandler(streamStarted, nullptr);
        {
            std::lock_guard lock(mutex);
            ready = true;
        }
        started.notify_one();
        QCoreApplication::exec();
    }).detach();
    std::unique_lock lock(mutex);
    started.wait(lock, [&] { return ready; });
}

// A bridge function by name, with its arguments as a JSON array. Returns
// {"result": ...}, or {"error": ...} for a name it does not know.
JNIEXPORT jstring JNICALL Java_io_github_issue_qsatip_Core_nativeCall(JNIEnv *env, jclass, jstring name, jstring args)
{
    const QString function = q(fromJava(env, name));
    const QJsonArray arguments = QJsonDocument::fromJson(QByteArray::fromStdString(fromJava(env, args))).array();
    QJsonObject reply;
    const auto it = calls().constFind(function);
    if (it == calls().constEnd()) {
        reply["error"] = QStringLiteral("no such call: ") + function;
    } else {
        QJsonValue result;
        QMetaObject::invokeMethod(qApp, [&] { result = (*it)(arguments); }, Qt::BlockingQueuedConnection);
        reply["result"] = result;
    }
    return env->NewStringUTF(QJsonDocument(reply).toJson(QJsonDocument::Compact).constData());
}

}
