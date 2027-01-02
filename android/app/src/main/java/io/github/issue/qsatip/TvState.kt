// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.content.Context
import android.content.SharedPreferences
import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import java.util.concurrent.Executors

/** What the core reports, as Compose state. Read and changed on the main thread. */
class TvState(private val player: TvPlayer, private val settings: SharedPreferences, private val context: Context) {
    var servers by mutableStateOf(listOf<Server>())
        private set
    var manualServers by mutableStateOf(listOf<String>())
        private set
    var channels by mutableStateOf(listOf<Channel>())
        private set
    /** "All channels", "TV", "Radio", then the favourites lists. */
    var channelViews by mutableStateOf(listOf<String>())
        private set
    var channelView by mutableIntStateOf(0)
        private set
    var status by mutableStateOf(Status())
        private set
    var guideUpdate by mutableStateOf(GuideUpdate())
        private set
    /** Goes up whenever the guide has new data, for screens to fetch again. */
    var guideVersion by mutableIntStateOf(0)
        private set
    var scan by mutableStateOf(ScanState())
        private set
    var finder by mutableStateOf(FinderState())
        private set
    var recordings by mutableStateOf(listOf<Recording>())
        private set
    var logos by mutableStateOf(LogoState())
        private set
    var transport by mutableIntStateOf(0)
    var channelOrder by mutableIntStateOf(0)
        private set
    var padBefore by mutableIntStateOf(0)
        private set
    var padAfter by mutableIntStateOf(0)
        private set
    /** Where recordings can go; read with [readStorages]. */
    var storages by mutableStateOf(listOf<Storage>())
        private set
    var recordingFolder by mutableStateOf("")
        private set
    /** Minutes of live TV kept on the phone to pause and go back in; 0 is off. */
    var timeshiftMinutes by mutableIntStateOf(settings.getInt("timeshiftMinutes", 30))
        private set
    /** The picture fills the screen in landscape, cut at the edges. */
    var fillScreen by mutableStateOf(settings.getBoolean("fillScreen", false))
        private set

    init {
        player.timeshiftMinutes = timeshiftMinutes
        player.subtitleLanguage = settings.getString("subtitleLanguage", "") ?: ""
    }

    private var httpDeclined by mutableStateOf(false)
    /** Offer HTTP, as the picture breaks up. */
    val offerHttp get() = status.packetLoss && !httpDeclined && playing is PlayerTarget.Live

    private var searchOpen by mutableStateOf(false)
    /** The channel search shows; also when it ran while the app was closed. */
    val searching get() = searchOpen || scan.running || scan.hasResult

    /** What the full-screen player shows; null while it is closed. */
    var playing by mutableStateOf<PlayerTarget?>(null)

    val currentServer get() = servers.getOrNull(status.currentServer)
    val favouriteLists get() = channelViews.drop(Core.FIRST_FAVOURITE_VIEW)
    /** The favourites list shown, if one is. */
    val shownList get() = (channelView - Core.FIRST_FAVOURITE_VIEW).takeIf { it >= 0 && it < favouriteLists.size }

    fun channel(index: Int) = channels.firstOrNull { it.index == index }

    private val main = Handler(Looper.getMainLooper())
    private val reader = Executors.newSingleThreadExecutor()
    private var changed = 0
    private var reading = false

    /**
     * Fetches what changed. Away from the main thread, as the core may be busy
     * with the guide, and the picture would stand still meanwhile.
     */
    fun refresh(what: Int) {
        if (what == Core.ALL_CHANGED) {
            read(what)()
            settingsChanged()
            return
        }
        changed = changed or what
        if (!reading)
            readNext()
    }

    private fun readNext() {
        val what = changed
        changed = 0
        reading = what != 0
        if (!reading || reader.isShutdown)
            return
        reader.execute {
            val show = read(what)
            main.post {
                show()
                readNext()
            }
        }
    }

    /** Returns what puts it into the state, for the main thread. */
    private fun read(what: Int): () -> Unit {
        val steps = mutableListOf<() -> Unit>()
        if (what and Core.SERVERS_CHANGED != 0) {
            val found = Core.servers()
            val manual = Core.manualServers()
            steps += { servers = found; manualServers = manual }
        }
        if (what and Core.CHANNELS_CHANGED != 0) {
            val list = Core.channels()
            val views = Core.channelViews()
            val view = Core.channelView()
            // Sorting the channels changes it too.
            val order = Core.channelOrder()
            steps += { channels = list; channelViews = views; channelView = view; channelOrder = order }
        }
        if (what and Core.GUIDE_CHANGED != 0) {
            val update = Core.guideUpdate()
            steps += { guideUpdate = update; guideVersion++ }
        }
        if (what and Core.SCAN_CHANGED != 0) {
            val state = Core.scanState()
            steps += { scan = state }
        }
        if (what and Core.FINDER_CHANGED != 0) {
            val state = Core.finderState()
            steps += { finder = state }
        }
        if (what and Core.RECORDINGS_CHANGED != 0) {
            val list = Core.recordings()
            steps += { recordings = list }
        }
        if (what and Core.LOGOS_CHANGED != 0) {
            val state = Core.logoState()
            steps += { logos = state }
        }
        if (what and Core.STATUS_CHANGED != 0) {
            val state = Core.status()
            // It changes by itself once a channel plays over HTTP.
            val via = Core.transport()
            steps += { status = state; transport = via }
        }
        return { steps.forEach { it() } }
    }

    fun release() = reader.shutdown()

    fun chooseFillScreen(fill: Boolean) {
        if (fill == fillScreen)
            return
        fillScreen = fill
        settings.edit().putBoolean("fillScreen", fill).apply()
    }

    private fun settingsChanged() {
        transport = Core.transport()
        channelOrder = Core.channelOrder()
        padBefore = Core.recordingPadBefore()
        padAfter = Core.recordingPadAfter()
    }

    fun play(channel: Channel) {
        Core.play(channel.index)
        playing = PlayerTarget.Live(channel)
    }

    /** Live TV stops; the recording plays in the player. */
    fun play(recording: Recording) {
        if (!recording.playable)
            return
        Core.stop()
        player.playFile(recording.file, growing = recording.state == "recording")
        playing = PlayerTarget.File(recording)
    }

    fun closePlayer() {
        player.stop()
        Core.stop()
        playing = null
    }

    fun pause(paused: Boolean) {
        player.pause(paused)
        Core.setPaused(paused)
    }

    /** null turns them off. The choice is kept for the next channels too. */
    fun selectSubtitles(track: SubtitleTrack?) {
        player.selectSubtitles(track)
        settings.edit().putString("subtitleLanguage", track?.language ?: "").apply()
    }

    fun changeChannelOrder(value: Int) {
        Core.setChannelOrder(value)
        settingsChanged()
    }

    fun changeTransport(value: Int) {
        Core.setTransport(value)
        settingsChanged()
    }

    fun useHttp() {
        Core.useHttp()
        settingsChanged()
    }

    /** Until the app starts again. */
    fun declineHttp() { httpDeclined = true }

    fun changeTimeshift(minutes: Int) {
        timeshiftMinutes = minutes
        player.timeshiftMinutes = minutes
        settings.edit().putInt("timeshiftMinutes", minutes).apply()
    }

    fun setPadding(before: Int, after: Int) {
        Core.setRecordingPadding(before, after)
        settingsChanged()
    }

    /** Drives come and go, so whenever the choice is shown. */
    fun readStorages() {
        if (reader.isShutdown)
            return
        reader.execute {
            val found = storages(context)
            val folder = Core.recordingFolder()
            main.post { storages = found; recordingFolder = folder }
        }
    }

    fun copy(recording: Recording, storage: Storage, move: Boolean, done: (String) -> Unit) =
        Export.toFolder(context, recording, storage.folder, move, done)

    fun copyAsMp4(recording: Recording, storage: Storage, done: (String) -> Unit) =
        Export.mp4ToFolder(context, recording, storage.folder, done)

    /** The storage a recording is on, null when there is only one. */
    fun storageOf(recording: Recording) =
        if (storages.size > 1) storages.find { recording.file.startsWith("${it.folder}/") } else null

    fun changeStorage(storage: Storage) {
        Core.setRecordingFolder(storage.folder)
        recordingFolder = storage.folder
    }

    /** Whether planned recordings start with the app closed. The user can allow it. */
    val recordsWhileClosed get() = RecordingService.onTime(context)

    /** Opens Android's page for it; false when there is none. */
    fun askRecordWhileClosed() = RecordingService.askOnTime(context)

    /** The guide update visits every transponder, so TV stops. */
    fun updateGuide() {
        closePlayer()
        Core.updateGuide()
    }

    var scanForm = ScanForm()
        private set

    fun openSearch() {
        scanForm = ScanForm().apply { offer(scan.systems) }
        searchOpen = true
    }
    fun closeSearch() { searchOpen = false }

    /** The search needs the tuner, so TV stops. */
    fun startSearch(options: ScanOptions) {
        closePlayer()
        Core.startScan(options)
    }

    fun detectSatellites() {
        closePlayer()
        Core.detectSatellites()
    }

    /** The signal finder shows, or what to look for is being chosen. */
    var finderOpen by mutableStateOf(false)
        private set
    /** It beeps, to turn the dish without looking at the phone. */
    var finderSound by mutableStateOf(settings.getBoolean("finderSound", true))
        private set

    fun openFinder() { finderOpen = true }

    fun closeFinder() {
        Core.stopFinder()
        finderOpen = false
    }

    /** It needs a tuner, so TV stops. */
    fun startFinder(input: Int, orbital: Int, transponder: Int) {
        closePlayer()
        Core.startFinder(input, orbital, transponder)
    }

    fun changeFinderSound(on: Boolean) {
        finderSound = on
        settings.edit().putBoolean("finderSound", on).apply()
    }

    /** Adds it to the first favourites list, made when there is none. */
    fun toggleFavourite(channel: Channel) {
        if (favouriteLists.isEmpty()) {
            val list = Core.addFavouriteList(tr(R.string.favourites)) - Core.FIRST_FAVOURITE_VIEW
            Core.setFavourite(channel.index, list, true)
        } else {
            Core.setFavourite(channel.index, 0, 0 !in channel.favouriteLists)
        }
    }
}

sealed interface PlayerTarget {
    data class Live(val channel: Channel) : PlayerTarget
    data class File(val recording: Recording) : PlayerTarget
}

val Recording.playable get() = file.isNotEmpty() && (state == "recording" || state == "done" || bytes > 0)
