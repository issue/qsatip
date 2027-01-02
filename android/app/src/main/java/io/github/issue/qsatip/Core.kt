// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.app.Activity
import android.app.Service
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.Process
import android.text.format.DateFormat
import org.json.JSONArray
import org.json.JSONObject

// What the core reports, as in bridge/QSatipBridge.h.

data class Server(val name: String, val host: String, val tuners: String, val manual: Boolean)

data class Channel(
    val index: Int,
    val row: Int,
    val number: Int,
    val name: String,
    val initials: String,
    val radio: Boolean,
    val hd: Boolean,
    val scrambled: Boolean,
    val favourite: Boolean,
    val favouriteLists: List<Int>,
    val hidden: Boolean,
    val renamed: Boolean,
    val originalName: String,
    val playable: Boolean,
    val hasGuide: Boolean,
    val nowTitle: String,
    val nowProgress: Double,
    val nextTitle: String,
    /** A file URL, empty when there is no logo. */
    val logo: String,
)

data class Status(
    val currentServer: Int = -1,
    val currentChannel: Int = -1,
    val channelName: String = "",
    val channelNumber: Int = 0,
    val loadingChannels: Boolean = false,
    val message: String = "",
    val streaming: Boolean = false,
    val videoRunning: Boolean = false,
    val paused: Boolean = false,
    val hasSignal: Boolean = false,
    val locked: Boolean = false,
    val signalLevel: Int = 0,
    val signalQuality: Int = 0,
    val bitrate: Double = 0.0,
    val nowTitle: String = "",
    val nowTime: String = "",
    val nowProgress: Double = 0.0,
    val nextTitle: String = "",
    val nextTime: String = "",
    val recordingCurrent: Boolean = false,
    val dataMissing: Boolean = false,
    /** The picture breaks up on the network, and [Core.useHttp] may help. */
    val packetLoss: Boolean = false,
)

data class GuideEvent(
    val channelIndex: Int,
    val channelName: String,
    val title: String,
    val shortText: String,
    val longText: String,
    val day: String,
    val timeText: String,
    val minutes: Int,
    val genre: String,
    val age: Int,
    val running: Boolean,
    val progress: Double,
    val startMs: Double,
    val endMs: Double,
)

data class Recording(
    val id: String,
    val channelName: String,
    val title: String,
    val description: String,
    val startMs: Double,
    val endMs: Double,
    /** "scheduled", "recording", "done", "failed" or "missed" */
    val state: String,
    val file: String,
    /** With its further parts, those that are there. */
    val files: List<String>,
    val error: String,
    val bytes: Double,
    val waiting: Boolean,
)

data class RecordingPlan(
    /** The titles of the running recordings. */
    val running: List<String>,
    /** When the next planned one begins, 0 without one. */
    val nextMs: Double,
)

data class LogoState(
    val enabled: Boolean = false,
    val ready: Boolean = false,
    val count: Int = 0,
    val status: String = "",
    val country: String = "",
    val automaticCountry: String = "",
    val automaticCountryName: String = "",
)

data class LogoCountry(val code: String, val name: String)

data class LogoChoice(val path: String, val url: String, val country: String)

data class GuideUpdate(val running: Boolean = false, val progress: Double = 0.0, val status: String = "")

data class ScanState(
    val systems: List<String> = emptyList(),
    val running: Boolean = false,
    val detecting: Boolean = false,
    val hasResult: Boolean = false,
    val progress: Double = 0.0,
    val status: String = "",
    val tvCount: Int = 0,
    val radioCount: Int = 0,
    val transponderCount: Int = 0,
    val found: List<String> = emptyList(),
    val locked: Boolean = false,
    /** In percent. Both 0 without a report from the server. */
    val signalLevel: Int = 0,
    val signalQuality: Int = 0,
)

/** Pointing a dish: how well one transponder comes in. */
data class FinderState(
    val running: Boolean = false,
    val checking: Boolean = false,
    val checkProgress: Double = 0.0,
    /** "waiting", "nothing", "signal", "found", "past", "checking", "checked" or "other" */
    val phase: String = "",
    val title: String = "",
    val text: String = "",
    val satellite: String = "",
    val transponder: String = "",
    val input: Int = 1,
    /** In percent. Level and quality are both 0 without a report from the server. */
    val level: Int = 0,
    val quality: Int = 0,
    val best: Int = 0,
) {
    val reported get() = level > 0 || quality > 0
}

data class ScanChoice(val value: String, val name: String)

data class SatellitePosition(val orbital: Int, val name: String, val satellites: String)

data class AntennaInput(val used: Boolean, val orbital: Int)

data class ScanOptions(
    /** "dvbt", "dvbc" or "dvbs" */
    val system: String,
    val region: String = "",
    val vhf: Boolean = false,
    val frequency: Double = 0.0,
    val symbolRate: Int = 0,
    val modulation: String = "",
    val src: Int = 1,
    val polarization: String = "",
)

/** The app core in C++ (libsatip, Qt). Qt runs on a thread of its own. */
object Core {
    const val SERVERS_CHANGED = 1
    const val CHANNELS_CHANGED = 2
    const val STATUS_CHANGED = 4
    const val GUIDE_CHANGED = 8
    const val SCAN_CHANGED = 16
    const val RECORDINGS_CHANGED = 32
    const val LOGOS_CHANGED = 64
    const val FINDER_CHANGED = 128
    const val ALL_CHANGED = 255

    /** The first channel view that is a favourites list. */
    const val FIRST_FAVOURITE_VIEW = 3

    private val main = Handler(Looper.getMainLooper())
    private var changeListener: ((Int) -> Unit)? = null
    private var streamListener: (() -> Unit)? = null
    private var app: Context? = null

    /** onChange gets the *_CHANGED flags, on the main thread. */
    fun setChangeListener(onChange: (Int) -> Unit) {
        changeListener = onChange
    }

    /** From the activity or the recording service, whichever comes first. */
    fun start(context: Context) {
        val started = app != null
        app = context.applicationContext
        // Qt's Java side holds the activity or service, as when Qt starts an app itself.
        // Qt Core reads it when it loads, so this comes first. The methods
        // are package-private.
        val qtNative = Class.forName("org.qtproject.qt.android.QtNative")
        qtNative.getDeclaredMethod("setClassLoader", ClassLoader::class.java)
            .apply { isAccessible = true }.invoke(null, javaClass.classLoader)
        if (context is Activity)
            qtNative.getDeclaredMethod("setActivity", Activity::class.java)
                .apply { isAccessible = true }.invoke(null, context)
        else if (context is Service)
            qtNative.getDeclaredMethod("setService", Service::class.java)
                .apply { isAccessible = true }.invoke(null, context)
        if (started)
            return
        // Android calls JNI_OnLoad only for libraries loaded here, and Qt's
        // needs it, so Qt goes first, in the order it depends on.
        val abi = (if (Process.is64Bit()) Build.SUPPORTED_64_BIT_ABIS else Build.SUPPORTED_32_BIT_ABIS).first()
        System.loadLibrary("c++_shared")
        for (name in listOf("Qt6Core", "Qt6Network", "Qt6Sql", "qsatip_jni")) {
            System.loadLibrary("${name}_$abi")
        }
        // Qt's plugins are files in the app's library folder.
        nativeStart(context.applicationInfo.nativeLibraryDir, language())
        updateLocale()
    }

    private fun language() = app!!.resources.configuration.locales[0].toLanguageTag()

    /** The language and the 24-hour clock can change while the app runs. */
    fun updateLocale() {
        call("setLanguage", language())
        call("setClock24", DateFormat.is24HourFormat(app))
    }

    /** Called on the main thread whenever a stream starts, after a zap or a reconnect too. */
    fun setStreamListener(listener: (() -> Unit)?) {
        streamListener = listener
    }

    // Servers

    fun servers() = list(call("servers")) { server(it) }
    fun selectServer(row: Int) = call("selectServer", row)
    /** An IP address, host:port or the URL of desc.xml. */
    fun addServer(address: String) = call("addServer", address)
    /** The addresses added by hand, as they were given. */
    fun manualServers() = strings(call("manualServers"))
    /** The server goes from the list, unless discovery still finds it. */
    fun removeManualServer(address: String) = call("removeManualServer", address)
    /** Merges the server's own channel list into the saved one. */
    fun importServerList() = call("importServerList")
    fun askForOrder() = call("askForOrder") as Boolean
    /** 0 not chosen yet, 1 the user's, 2 the server's. */
    fun channelOrder() = call("channelOrder") as Int
    fun setChannelOrder(order: Int) = call("setChannelOrder", order)
    /** 0 RTP over UDP, 1 RTP over TCP, 2 HTTP. */
    fun transport() = call("transport") as Int
    fun setTransport(transport: Int) = call("setTransport", transport)
    /** Tries the channel over HTTP, and keeps to it if it plays. */
    fun useHttp() = call("useHttp")

    // Channels

    fun channels() = list(call("channels")) { channel(it) }
    /** The playable channels with [text] in their name, whatever the view. */
    fun searchChannels(text: String) = list(call("searchChannels", text)) { channel(it) }
    fun setChannelFilter(text: String) = call("setChannelFilter", text)
    /** "All channels", "TV", "Radio", then the favourites lists. */
    fun channelViews() = strings(call("channelViews"))
    fun channelView() = call("channelView") as Int
    fun setChannelView(view: Int) = call("setChannelView", view)
    fun setEditing(editing: Boolean) = call("setEditing", editing)
    fun canReorder() = call("canReorder") as Boolean
    fun moveChannel(fromRow: Int, toRow: Int) = call("moveChannel", fromRow, toRow)
    fun renameChannel(channelIndex: Int, name: String) = call("renameChannel", channelIndex, name)
    fun setChannelHidden(channelIndex: Int, hidden: Boolean) = call("setChannelHidden", channelIndex, hidden)
    fun removeChannel(channelIndex: Int) = call("removeChannel", channelIndex)
    fun sortChannelsByName() = call("sortChannelsByName")
    fun sortChannelsByNumber() = call("sortChannelsByNumber")
    fun setFavourite(channelIndex: Int, list: Int, favourite: Boolean) =
        call("setFavourite", channelIndex, list, favourite)
    /** Returns the view of the new list. */
    fun addFavouriteList(name: String) = call("addFavouriteList", name) as Int
    fun renameFavouriteList(list: Int, name: String) = call("renameFavouriteList", list, name)
    fun removeFavouriteList(list: Int) = call("removeFavouriteList", list)

    // Guide

    fun guideEvents(channelIndex: Int) = list(call("guideEvents", channelIndex)) { guideEvent(it) }
    fun searchGuide(text: String) = list(call("searchGuide", text)) { guideEvent(it) }
    fun updateGuide() = call("updateGuide")
    fun cancelGuideUpdate() = call("cancelGuideUpdate")
    fun guideUpdate() = (call("guideUpdate") as JSONObject).let {
        GuideUpdate(it.getBoolean("running"), it.getDouble("progress"), it.getString("status"))
    }

    // Channel search and antenna

    fun scanState() = (call("scanState") as JSONObject).let {
        ScanState(
            strings(it.getJSONArray("systems")), it.getBoolean("running"), it.getBoolean("detecting"),
            it.getBoolean("hasResult"), it.getDouble("progress"), it.getString("status"), it.getInt("tvCount"),
            it.getInt("radioCount"), it.getInt("transponderCount"), strings(it.getJSONArray("found")),
            it.getBoolean("locked"), it.getInt("signalLevel"), it.getInt("signalQuality"),
        )
    }
    fun scanCountries(system: String) = list(call("scanCountries", system)) { scanChoice(it) }
    fun scanRegions(system: String, country: String) = list(call("scanRegions", system, country)) { scanChoice(it) }
    fun scanDefaultCountry(system: String) = call("scanDefaultCountry", system) as String
    /** Stops playback, because the search needs the tuner. False when it can't start. */
    fun startScan(options: ScanOptions) = call(
        "startScan",
        JSONObject()
            .put("system", options.system).put("region", options.region).put("vhf", options.vhf)
            .put("frequency", options.frequency).put("symbolRate", options.symbolRate)
            .put("modulation", options.modulation).put("src", options.src)
            .put("polarization", options.polarization),
    ) as Boolean
    fun cancelScan() = call("cancelScan")
    fun saveScan() = call("saveScan")
    fun discardScan() = call("discardScan")
    fun satellitePositions() = list(call("satellitePositions")) {
        SatellitePosition(it.getInt("orbital"), it.getString("name"), it.getString("satellites"))
    }
    fun positionName(orbital: Int) = call("positionName", orbital) as String
    fun antenna() = list(call("antenna")) { AntennaInput(it.getBoolean("used"), it.getInt("orbital")) }
    fun setAntenna(src: Int, input: AntennaInput) =
        call("setAntenna", src, JSONObject().put("used", input.used).put("orbital", input.orbital))
    fun setInputCount(count: Int) = call("setInputCount", count)
    fun detectSatellites() = call("detectSatellites") as Boolean

    // Signal finder

    fun finderState() = (call("finderState") as JSONObject).let {
        FinderState(
            it.getBoolean("running"), it.getBoolean("checking"), it.getDouble("checkProgress"), it.getString("phase"),
            it.getString("title"), it.getString("text"), it.getString("satellite"), it.getString("transponder"),
            it.getInt("input"), it.getInt("level"), it.getInt("quality"), it.getInt("best"),
        )
    }
    /** The transponders of a satellite, the ones likely to be on air first. */
    fun finderTransponders(orbital: Int) = strings(call("finderTransponders", orbital))
    /** [transponder] is a place in that list. Stops playback. False when it can't start. */
    fun startFinder(input: Int, orbital: Int, transponder: Int) =
        call("startFinder", input, orbital, transponder) as Boolean
    fun stopFinder() = call("stopFinder")
    /** Lets go of the tuner while the app is in the background. */
    fun pauseFinder(paused: Boolean) = call("pauseFinder", paused)
    fun resetFinderBest() = call("resetFinderBest")
    /** Tries the known satellites, which takes up to a minute. */
    fun checkSatellite() = call("checkSatellite")

    // Recordings

    fun recordings() = list(call("recordings")) {
        Recording(
            it.getString("id"), it.getString("channelName"), it.getString("title"), it.getString("description"),
            it.getDouble("startMs"), it.getDouble("endMs"), it.getString("state"), it.getString("file"),
            strings(it.getJSONArray("files")),
            it.getString("error"), it.getDouble("bytes"), it.getBoolean("waiting"),
        )
    }
    fun toggleRecording() = call("toggleRecording")
    fun recordEvent(event: GuideEvent) = call("recordEvent", json(event)) as Boolean
    fun isPlanned(channelIndex: Int, startMs: Double) = call("isPlanned", channelIndex, startMs) as Boolean
    fun stopRecording(id: String) = call("stopRecording", id)
    fun removeRecording(id: String, deleteFile: Boolean) = call("removeRecording", id, deleteFile)
    /** [file] is a complete copy, which joins the list. */
    fun recordingCopied(id: String, file: String) = call("recordingCopied", id, file) as Boolean
    /** [file] is a complete copy, which takes the recording's place. */
    fun recordingMoved(id: String, file: String) = call("recordingMoved", id, file) as Boolean
    fun renameRecording(id: String, name: String) = call("renameRecording", id, name) as Boolean
    fun retryRecording(id: String) = call("retryRecording", id)
    fun recordingPlan() = (call("recordingPlan") as JSONObject).let {
        RecordingPlan(strings(it.getJSONArray("running")), it.getDouble("nextMs"))
    }
    fun recordingFolder() = call("recordingFolder") as String
    fun setRecordingFolder(folder: String) = call("setRecordingFolder", folder)
    fun recordingPadBefore() = call("recordingPadBefore") as Int
    fun recordingPadAfter() = call("recordingPadAfter") as Int
    fun setRecordingPadding(before: Int, after: Int) = call("setRecordingPadding", before, after)

    // Logos

    fun logoState() = (call("logoState") as JSONObject).let {
        LogoState(
            it.getBoolean("enabled"), it.getBoolean("ready"), it.getInt("count"), it.getString("status"),
            it.getString("country"), it.getString("automaticCountry"), it.getString("automaticCountryName"),
        )
    }
    fun setLogosEnabled(enabled: Boolean) = call("setLogosEnabled", enabled)
    fun logoCountries() = list(call("logoCountries")) { LogoCountry(it.getString("code"), it.getString("name")) }
    fun setLogoCountry(code: String) = call("setLogoCountry", code)
    fun reloadLogos() = call("reloadLogos")
    fun logoCandidates(channelIndex: Int) = list(call("logoCandidates", channelIndex)) { logoChoice(it) }
    fun searchLogos(text: String) = list(call("searchLogos", text)) { logoChoice(it) }
    /** "" for automatic, "none" for no logo, or a path from a LogoChoice. */
    fun channelLogo(channelIndex: Int) = call("channelLogo", channelIndex) as String
    fun setChannelLogo(channelIndex: Int, path: String) = call("setChannelLogo", channelIndex, path)

    // Log

    fun logText() = call("logText") as String
    fun clearLog() = call("clearLog")
    fun detailedLog() = call("detailedLog") as Boolean
    fun setDetailedLog(on: Boolean) = call("setDetailedLog", on)

    // Playback

    fun play(channelIndex: Int) = call("play", channelIndex)
    fun stop() = call("stop")
    fun setPaused(paused: Boolean) = call("setPaused", paused)
    fun status() = (call("status") as JSONObject).let {
        Status(
            it.getInt("currentServer"), it.getInt("currentChannel"), it.getString("channelName"),
            it.getInt("channelNumber"), it.getBoolean("loadingChannels"), it.getString("message"),
            it.getBoolean("streaming"), it.getBoolean("videoRunning"), it.getBoolean("paused"),
            it.getBoolean("hasSignal"), it.getBoolean("locked"), it.getInt("signalLevel"),
            it.getInt("signalQuality"), it.getDouble("bitrate"), it.getString("nowTitle"),
            it.getString("nowTime"), it.getDouble("nowProgress"), it.getString("nextTitle"),
            it.getString("nextTime"), it.getBoolean("recordingCurrent"), it.getBoolean("dataMissing"),
            it.getBoolean("packetLoss"),
        )
    }
    /** From the player: the picture shows. info is like "720×576 MPEG-2". */
    fun videoStarted(info: String) = call("videoStarted", info)

    // From Qt's thread.
    @JvmStatic
    fun onChanged(what: Int) {
        main.post {
            changeListener?.invoke(what)
            if (what and (RECORDINGS_CHANGED or GUIDE_CHANGED or SCAN_CHANGED) != 0)
                app?.let { RecordingService.update(it) }
        }
    }

    @JvmStatic
    fun onStream() {
        main.post { streamListener?.invoke() }
    }

    // --- JSON ---

    private fun call(name: String, vararg args: Any): Any? {
        val reply = JSONObject(nativeCall(name, JSONArray(args.toList()).toString()))
        if (reply.has("error"))
            throw IllegalArgumentException(reply.getString("error"))
        return reply.opt("result").takeIf { it != JSONObject.NULL }
    }

    private fun <T> list(value: Any?, convert: (JSONObject) -> T): List<T> {
        val array = value as? JSONArray ?: return emptyList()
        return List(array.length()) { convert(array.getJSONObject(it)) }
    }

    private fun strings(value: Any?): List<String> {
        val array = value as? JSONArray ?: return emptyList()
        return List(array.length()) { array.getString(it) }
    }

    private fun ints(array: JSONArray) = List(array.length()) { array.getInt(it) }

    private fun server(o: JSONObject) =
        Server(o.getString("name"), o.getString("host"), o.getString("tuners"), o.getBoolean("manual"))

    private fun channel(o: JSONObject) = Channel(
        o.getInt("index"), o.getInt("row"), o.getInt("number"), o.getString("name"), o.getString("initials"),
        o.getBoolean("radio"), o.getBoolean("hd"), o.getBoolean("scrambled"), o.getBoolean("favourite"),
        ints(o.getJSONArray("favouriteLists")), o.getBoolean("hidden"), o.getBoolean("renamed"),
        o.getString("originalName"), o.getBoolean("playable"), o.getBoolean("hasGuide"), o.getString("nowTitle"),
        o.getDouble("nowProgress"), o.getString("nextTitle"), o.getString("logo"),
    )

    private fun guideEvent(o: JSONObject) = GuideEvent(
        o.getInt("channelIndex"), o.getString("channelName"), o.getString("title"), o.getString("shortText"),
        o.getString("longText"), o.getString("day"), o.getString("timeText"), o.getInt("minutes"),
        o.getString("genre"), o.getInt("age"), o.getBoolean("running"), o.getDouble("progress"),
        o.getDouble("startMs"), o.getDouble("endMs"),
    )

    private fun json(e: GuideEvent) = JSONObject()
        .put("channelIndex", e.channelIndex).put("channelName", e.channelName).put("title", e.title)
        .put("shortText", e.shortText).put("longText", e.longText).put("day", e.day).put("timeText", e.timeText)
        .put("minutes", e.minutes).put("genre", e.genre).put("age", e.age).put("running", e.running)
        .put("progress", e.progress).put("startMs", e.startMs).put("endMs", e.endMs)

    private fun scanChoice(o: JSONObject) = ScanChoice(o.getString("value"), o.getString("name"))

    private fun logoChoice(o: JSONObject) = LogoChoice(o.getString("path"), o.getString("url"), o.getString("country"))

    @JvmStatic private external fun nativeStart(pluginDir: String, language: String)
    @JvmStatic private external fun nativeCall(name: String, args: String): String
}
