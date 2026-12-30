// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip.tv

import android.content.SharedPreferences
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.view.KeyEvent
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import io.github.issue.qsatip.Channel
import io.github.issue.qsatip.Core
import io.github.issue.qsatip.Export
import io.github.issue.qsatip.GuideEvent
import io.github.issue.qsatip.PlayerMode
import io.github.issue.qsatip.PlayerTarget
import io.github.issue.qsatip.Recording
import io.github.issue.qsatip.ScanForm
import io.github.issue.qsatip.Storage
import io.github.issue.qsatip.TvPlayer
import io.github.issue.qsatip.TvState
import io.github.issue.qsatip.playable
import java.io.File

enum class Screen { LIVE, CONTROLS, PAGE, SEARCH, CHANNELS, GUIDE, RECORDINGS, SETTINGS, LICENSES, SCAN }

enum class Key { UP, DOWN, LEFT, RIGHT, OK, HOLD }

enum class Control { PLAY, BACK, AHEAD, LIVE, RECORD, SOUND, SUBTITLES, RED, GUIDE, CHANNELS, STOP }

/** A question with a few answers, at the right of the screen. */
class Picker(
    val title: String,
    val options: List<String>,
    val selected: Int = -1,
    val text: String = "",
    val onPick: (Int) -> Unit,
)

/** [heading] is shown above the first one of a group. */
class Setting(val name: String, val value: String, val heading: String = "", val onOk: () -> Unit)

/** Asks for a number, such as a frequency. */
class NumberQuestion(val title: String, val label: String, val value: String, val onDone: (String) -> Unit)

class RecordingGroup(val title: String, val recordings: List<Recording>)

const val HALF_HOUR = 30 * 60_000L
/** What the guide shows at once. */
const val GUIDE_SPAN = 5 * HALF_HOUR

private val startChoices = listOf("Last channel", "Channel list", "Guide")
internal val rail = listOf(Screen.SEARCH, Screen.CHANNELS, Screen.GUIDE, Screen.RECORDINGS, Screen.SETTINGS)

/** What the TV shows, moved by the remote's keys. Used on the main thread. */
class TvUi(
    private val tv: TvState,
    private val player: TvPlayer,
    private val settings: SharedPreferences,
    private val leave: () -> Unit,
) {
    private val main = Handler(Looper.getMainLooper())

    val red = RedButton(tv, player) { failed ->
        if (screen == Screen.PAGE) {
            close()
            if (failed) say("The page could not be loaded")
        }
    }

    private var wantedScreen by mutableStateOf(Screen.CHANNELS)
    /** Without anything playing, the channel list takes the picture's place. */
    val screen get() = when {
        // Also when it ran while the app was closed.
        scanning -> Screen.SCAN
        wantedScreen == Screen.LIVE || wantedScreen == Screen.CONTROLS || wantedScreen == Screen.PAGE ->
            if (tv.playing == null) Screen.CHANNELS else wantedScreen
        else -> wantedScreen
    }

    /** A channel search runs, or waits for its channels to be saved. */
    val scanning get() = tv.scan.hasResult || (tv.scan.running && !tv.scan.detecting)

    var railOpen by mutableStateOf(false)
        private set
    var railAt by mutableIntStateOf(0)
        private set
    /** The programme over the lower part of the picture. */
    var banner by mutableStateOf(false)
        private set
    var note by mutableStateOf("")
        private set
    var digits by mutableStateOf("")
        private set
    var picker by mutableStateOf<Picker?>(null)
        private set
    var pickerAt by mutableIntStateOf(0)
        private set
    var addingServer by mutableStateOf(false)
    var renaming by mutableStateOf<Recording?>(null)
    var asking by mutableStateOf<NumberQuestion?>(null)

    var control by mutableStateOf(Control.PLAY)
        private set
    var channelAt by mutableIntStateOf(0)
        private set
    var searchText by mutableStateOf("")
        private set
    var found by mutableStateOf(listOf<Channel>())
        private set
    /** What [found] was found for. */
    var foundFor by mutableStateOf("")
        private set
    /** -1 is the text field. */
    var foundAt by mutableIntStateOf(-1)
        private set
    /** Goes up to show the keyboard. */
    var keyboard by mutableIntStateOf(0)
        private set
    var settingAt by mutableIntStateOf(0)
        private set
    var scanAt by mutableIntStateOf(0)
        private set
    var groupAt by mutableIntStateOf(0)
        private set
    var recordingAt by mutableIntStateOf(0)
        private set

    var guideRow by mutableIntStateOf(0)
        private set
    /** A moment within the chosen programme. */
    var guideTime by mutableLongStateOf(0L)
        private set
    var guideStart by mutableLongStateOf(0L)
        private set
    /** Programmes by channel index, as far as they were needed. */
    val events = mutableStateMapOf<Int, List<GuideEvent>>()

    // While the remote skips through channels: where it is, before that one plays.
    private var pending by mutableStateOf<Channel?>(null)
    private var tunedAt = 0L
    private var previous: Channel? = null
    private var started = false
    private var leaveAsked = 0L
    // Playing when the app went out of sight.
    private var resume: PlayerTarget? = null

    val playable get() = tv.channels.filter { it.playable }

    /** The channel playing, or about to. */
    val channel: Channel?
        get() = pending ?: (tv.playing as? PlayerTarget.Live)?.let { tv.channel(it.channel.index) ?: it.channel }
    val switching get() = pending != null

    // --- Start and end ---

    private var startWith
        get() = settings.getInt("tvStart", 0).coerceIn(startChoices.indices)
        set(value) = settings.edit().putInt("tvStart", value).apply()

    /** Called whenever the channels change: at the start, the first ones begin it. */
    fun channelsChanged() {
        if (started || playable.isEmpty())
            return
        started = true
        val name = settings.getString("tvChannel", null)
        val last = playable.firstOrNull { it.name == name }
        when {
            wantedScreen != Screen.CHANNELS || railOpen || tv.playing != null -> {}
            startWith == 0 && last != null -> tune(last)
            startWith == 2 -> open(Screen.GUIDE)
            else -> channelAt = maxOf(0, tv.channels.indexOfFirst { it.name == name })
        }
    }

    /** Off the screen: a TV doesn't go on playing, and the server's tuner is free. */
    fun hidden() {
        cancel(TUNE)
        pending = null
        resume = tv.playing
        tv.closePlayer()
    }

    fun shown() {
        val target = resume ?: return
        resume = null
        when (target) {
            is PlayerTarget.Live -> tune(tv.channel(target.channel.index) ?: target.channel)
            is PlayerTarget.File -> open(Screen.RECORDINGS)
        }
    }

    // --- Keys ---

    // OK acts when released, as holding it means something else.
    private var okDown = false
    private var okHeld = false

    /** From the activity, before the views see it. */
    fun onKey(event: KeyEvent): Boolean {
        val down = event.action == KeyEvent.ACTION_DOWN
        val first = down && event.repeatCount == 0
        val code = event.keyCode
        // Its rows take the focus themselves.
        if (screen == Screen.LICENSES && picker == null)
            return false
        // Channels and recordings need the tuner too.
        if (scanning && code !in scanKeys)
            return code != KeyEvent.KEYCODE_BACK && code !in KeyEvent.KEYCODE_VOLUME_UP..KeyEvent.KEYCODE_VOLUME_DOWN &&
                code != KeyEvent.KEYCODE_VOLUME_MUTE
        if (screen == Screen.PAGE && picker == null && pageKey(event))
            return true
        when (code) {
            // The field keeps the focus, so numbers go into it.
            in KeyEvent.KEYCODE_0..KeyEvent.KEYCODE_9, in KeyEvent.KEYCODE_NUMPAD_0..KeyEvent.KEYCODE_NUMPAD_9 -> when {
                screen == Screen.SEARCH && picker == null && !railOpen -> return false
                first -> digit(if (code <= KeyEvent.KEYCODE_9) code - KeyEvent.KEYCODE_0 else code - KeyEvent.KEYCODE_NUMPAD_0)
            }
            KeyEvent.KEYCODE_DPAD_UP -> if (down) press(Key.UP, first)
            KeyEvent.KEYCODE_DPAD_DOWN -> if (down) press(Key.DOWN, first)
            KeyEvent.KEYCODE_DPAD_LEFT -> if (down) press(Key.LEFT, first)
            KeyEvent.KEYCODE_DPAD_RIGHT -> if (down) press(Key.RIGHT, first)
            KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER,
            KeyEvent.KEYCODE_BUTTON_A -> when {
                first -> { okDown = true; okHeld = false }
                down -> if (okDown && !okHeld) { okHeld = true; press(Key.HOLD, true) }
                else -> {
                    if (okDown && !okHeld) press(Key.OK, true)
                    okDown = false
                }
            }
            KeyEvent.KEYCODE_MENU -> if (first) press(Key.HOLD, true)
            KeyEvent.KEYCODE_CHANNEL_UP, KeyEvent.KEYCODE_PAGE_UP -> if (down) channelKey(1, first)
            KeyEvent.KEYCODE_CHANNEL_DOWN, KeyEvent.KEYCODE_PAGE_DOWN -> if (down) channelKey(-1, first)
            KeyEvent.KEYCODE_LAST_CHANNEL -> if (first) previous?.let { tune(it) }
            KeyEvent.KEYCODE_GUIDE -> if (first) { if (screen == Screen.GUIDE) close() else open(Screen.GUIDE) }
            KeyEvent.KEYCODE_INFO -> if (first && screen == Screen.LIVE) { if (banner) banner = false else showBanner() }
            KeyEvent.KEYCODE_PROG_RED -> if (first && (screen == Screen.LIVE || screen == Screen.CONTROLS)) openPage()
            KeyEvent.KEYCODE_MEDIA_RECORD -> if (first) record()
            KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE -> if (first) pause(!player.paused)
            KeyEvent.KEYCODE_MEDIA_PLAY -> if (first) pause(false)
            KeyEvent.KEYCODE_MEDIA_PAUSE -> if (first) pause(true)
            KeyEvent.KEYCODE_MEDIA_STOP -> if (first) stop()
            KeyEvent.KEYCODE_MEDIA_REWIND -> if (down) skip(-10.0)
            KeyEvent.KEYCODE_MEDIA_FAST_FORWARD -> if (down) skip(30.0)
            else -> return false
        }
        return true
    }

    /** [first] is false while a key is held and repeats. */
    private fun press(key: Key, first: Boolean) {
        val open = picker
        when {
            digits.isNotEmpty() && key == Key.OK -> tuneDigits()
            open != null -> pickerKey(open, key)
            railOpen -> railKey(key)
            else -> when (screen) {
                Screen.LIVE -> liveKey(key, first)
                Screen.CONTROLS -> controlsKey(key)
                Screen.SEARCH -> searchKey(key)
                Screen.CHANNELS -> channelsKey(key)
                Screen.GUIDE -> guideKey(key)
                Screen.RECORDINGS -> recordingsKey(key)
                Screen.SETTINGS -> settingsKey(key)
                Screen.PAGE, Screen.LICENSES -> {}
                Screen.SCAN -> scanKey(key)
            }
        }
    }

    fun back() {
        when {
            picker != null -> picker = null
            railOpen -> railOpen = false
            scanning -> if (tv.scan.running) confirmStop() else confirmDiscard()
            screen == Screen.LICENSES || screen == Screen.SCAN -> wantedScreen = Screen.SETTINGS
            screen == Screen.CONTROLS -> hideControls()
            screen == Screen.LIVE && tv.playing is PlayerTarget.File -> stop()
            screen == Screen.LIVE && banner && player.showing -> banner = false
            screen == Screen.LIVE || (screen == Screen.CHANNELS && tv.playing == null) -> askLeave()
            else -> close()
        }
    }

    private fun askLeave() {
        val now = SystemClock.uptimeMillis()
        if (now - leaveAsked < 3000) {
            leave()
        } else {
            leaveAsked = now
            say("Press Back again to leave")
        }
    }

    /** Back to the picture, or to the channel list when nothing plays. */
    private fun close() {
        railOpen = false
        banner = false
        if (tv.playing != null) wantedScreen = Screen.LIVE else open(Screen.CHANNELS)
    }

    fun open(to: Screen) {
        railOpen = false
        picker = null
        banner = false
        when (to) {
            Screen.SEARCH -> {
                search("")
                keyboard++
            }
            Screen.CHANNELS -> channelAt = maxOf(0, tv.channels.indexOfFirst { it.index == channel?.index })
            Screen.GUIDE -> {
                guideTime = System.currentTimeMillis()
                guideStart = halfHour(guideTime)
                guideRow = maxOf(0, playable.indexOfFirst { it.index == channel?.index })
            }
            Screen.RECORDINGS -> { groupAt = 0; recordingAt = 0; tv.readStorages() }
            Screen.SETTINGS -> tv.readStorages()
            Screen.SCAN -> { scanAt = 0; tv.openSearch() }
            else -> {}
        }
        wantedScreen = to
    }

    private fun openRail() {
        railAt = maxOf(0, rail.indexOf(screen))
        railOpen = true
    }

    private fun railKey(key: Key) {
        when (key) {
            Key.UP -> railAt = maxOf(0, railAt - 1)
            Key.DOWN -> railAt = minOf(rail.lastIndex, railAt + 1)
            Key.OK -> if (rail[railAt] == screen) railOpen = false else open(rail[railAt])
            Key.RIGHT -> railOpen = false
            else -> {}
        }
    }

    private fun ask(picker: Picker) {
        this.picker = picker
        pickerAt = picker.selected.coerceAtLeast(0)
    }

    private fun pickerKey(open: Picker, key: Key) {
        when (key) {
            Key.UP -> pickerAt = maxOf(0, pickerAt - 1)
            Key.DOWN -> pickerAt = minOf(open.options.lastIndex, pickerAt + 1)
            Key.LEFT -> picker = null
            Key.OK -> {
                // First, as the answer may ask again.
                picker = null
                open.onPick(pickerAt)
            }
            else -> {}
        }
    }

    private fun say(text: String) {
        note = text
        later(NOTE, 2500) { note = "" }
    }

    // --- HbbTV pages ---

    private fun openPage() {
        if (tv.playing !is PlayerTarget.Live || !tv.status.hasApplications)
            return
        cancel(BANNER)
        banner = false
        wantedScreen = Screen.PAGE
        say("Hold Back to close, hold OK for the colour keys")
    }

    private var backHeld = false

    private fun pageKey(event: KeyEvent): Boolean {
        val down = event.action == KeyEvent.ACTION_DOWN
        val first = down && event.repeatCount == 0
        val code = event.keyCode
        when (code) {
            KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER, KeyEvent.KEYCODE_BUTTON_A -> when {
                first -> { okDown = true; okHeld = false }
                down -> if (okDown && !okHeld) { okHeld = true; colourKeys() }
                else -> {
                    if (okDown && !okHeld) red.press(RedButton.ENTER)
                    okDown = false
                }
            }
            // Closes the page when it has no use for it, or when held.
            KeyEvent.KEYCODE_BACK -> when {
                first -> backHeld = false
                down -> if (!backHeld) { backHeld = true; close() }
                !backHeld -> red.press(RedButton.BACK) { used -> if (!used && screen == Screen.PAGE) close() }
            }
            KeyEvent.KEYCODE_MENU -> if (first) colourKeys()
            else -> {
                val key = RedButton.keys[code] ?: return false
                if (down) red.press(key)
            }
        }
        return true
    }

    /** For remotes without them. */
    private fun colourKeys() = ask(Picker("Colour keys", listOf("Red", "Green", "Yellow", "Blue", "Close the page")) {
        if (it < 4) red.press(RedButton.RED + it) else close()
    })

    // --- Watching ---

    private fun liveKey(key: Key, first: Boolean) {
        if (tv.playing is PlayerTarget.File) {
            when (key) {
                Key.LEFT -> skip(-10.0)
                Key.RIGHT -> skip(30.0)
                else -> showControls(Control.PLAY)
            }
            return
        }
        when (key) {
            Key.UP -> zap(1, first)
            Key.DOWN -> zap(-1, first)
            Key.LEFT -> open(Screen.CHANNELS)
            Key.RIGHT -> open(Screen.GUIDE)
            Key.OK, Key.HOLD -> showControls(Control.PLAY)
        }
    }

    private fun showBanner() {
        banner = true
        later(BANNER, 5000) { banner = false }
    }

    fun tune(to: Channel) {
        cancel(TUNE)
        pending = null
        tunedAt = SystemClock.uptimeMillis()
        val now = (tv.playing as? PlayerTarget.Live)?.channel
        if (now != null && now.index != to.index)
            previous = now
        wantedScreen = Screen.LIVE
        railOpen = false
        showBanner()
        // The same channel plays on.
        if (now?.index == to.index && tv.status.streaming)
            return
        if (player.paused)
            tv.pause(false)
        // Or its last picture would stand until the new channel has one.
        player.stop()
        tv.play(to)
        settings.edit().putString("tvChannel", to.name).apply()
    }

    private fun zap(step: Int, first: Boolean) {
        val list = playable
        if (list.isEmpty() || tv.playing is PlayerTarget.File)
            return
        val at = list.indexOfFirst { it.index == channel?.index }
        val to = if (at < 0) list.first() else list[(at + step).mod(list.size)]
        val quick = !first || pending != null || SystemClock.uptimeMillis() - tunedAt < 700
        if (!quick) {
            tune(to)
            return
        }
        // Skipping through: only the channel it stops at is tuned.
        pending = to
        wantedScreen = Screen.LIVE
        banner = true
        cancel(BANNER)
        later(TUNE, 500) { tune(to) }
    }

    private fun channelKey(step: Int, first: Boolean) {
        when {
            picker != null || railOpen -> {}
            // Lists have the first channel at the top, so up goes back.
            screen == Screen.CHANNELS -> channelAt = (channelAt - step * 7).coerceIn(0, maxOf(0, tv.channels.lastIndex))
            screen == Screen.GUIDE -> guideRow = (guideRow - step * 6).coerceIn(0, maxOf(0, playable.lastIndex))
            screen == Screen.LIVE || screen == Screen.CONTROLS -> zap(step, first)
            else -> {}
        }
    }

    private fun digit(digit: Int) {
        if (picker != null || railOpen || screen == Screen.SETTINGS || screen == Screen.RECORDINGS || screen == Screen.SCAN)
            return
        digits = (digits + digit).takeLast(4)
        // No need to wait when no other number begins like this.
        val more = playable.any { it.number > digits.toInt() && it.number.toString().startsWith(digits) }
        if (more) later(DIGITS, 1500) { tuneDigits() } else later(DIGITS, 300) { tuneDigits() }
    }

    private fun tuneDigits() {
        cancel(DIGITS)
        val number = digits.toInt()
        digits = ""
        val to = playable.firstOrNull { it.number == number }
        if (to != null) tune(to) else say("No channel $number")
    }

    /** The number typed so far, with its channel's name. */
    val typed get() = if (digits.isEmpty()) "" else
        listOfNotNull(digits, playable.firstOrNull { it.number == digits.toInt() }?.name).joinToString("  ")

    private fun showControls(at: Control) {
        control = at
        wantedScreen = Screen.CONTROLS
        keepControls()
    }

    private fun keepControls(): Unit = later(BANNER, 8000) { if (picker == null) hideControls() else keepControls() }

    private fun hideControls() {
        if (wantedScreen == Screen.CONTROLS)
            wantedScreen = Screen.LIVE
        banner = false
    }

    private val timeline get() =
        (player.mode == PlayerMode.TIMESHIFT || player.mode == PlayerMode.FILE) && player.duration > 0

    /** Behind on purpose: playing live is a few seconds behind too, more after a hiccup. */
    private val behind get() = player.mode == PlayerMode.TIMESHIFT && player.duration - player.position > 9

    fun controls() = buildList {
        val live = tv.playing is PlayerTarget.Live
        add(Control.PLAY)
        if (timeline) {
            add(Control.BACK)
            if (!live || behind) add(Control.AHEAD)
        }
        if (live && timeline && behind) add(Control.LIVE)
        if (live) add(Control.RECORD)
        if (player.audioTracks.size > 1) add(Control.SOUND)
        if (player.subtitleTracks.isNotEmpty()) add(Control.SUBTITLES)
        if (live && tv.status.hasApplications) add(Control.RED)
        if (live) {
            add(Control.GUIDE)
            add(Control.CHANNELS)
        } else {
            add(Control.STOP)
        }
    }

    private fun controlsKey(key: Key) {
        keepControls()
        val list = controls()
        val at = list.indexOf(control).coerceAtLeast(0)
        when (key) {
            Key.LEFT -> control = list[maxOf(0, at - 1)]
            Key.RIGHT -> control = list[minOf(list.lastIndex, at + 1)]
            Key.OK -> use(list[at])
            Key.UP, Key.DOWN -> hideControls()
            Key.HOLD -> {}
        }
    }

    private fun use(control: Control) {
        when (control) {
            Control.PLAY -> pause(!player.paused && !player.ended)
            Control.BACK -> skip(-10.0)
            Control.AHEAD -> skip(30.0)
            Control.LIVE -> {
                player.goLive()
                this.control = Control.PLAY
            }
            Control.RECORD -> record()
            Control.SOUND -> {
                val tracks = player.audioTracks
                ask(Picker("Sound", tracks.map { it.title }, tracks.indexOfFirst { it.index == player.selectedAudio }) {
                    player.selectAudio(tracks[it])
                })
            }
            Control.SUBTITLES -> {
                val tracks = player.subtitleTracks
                ask(Picker("Subtitles", listOf("Off") + tracks.map { it.title },
                    tracks.indexOfFirst { it.id == player.selectedSubtitles } + 1) {
                    tv.selectSubtitles(tracks.getOrNull(it - 1))
                })
            }
            Control.RED -> openPage()
            Control.GUIDE -> open(Screen.GUIDE)
            Control.CHANNELS -> open(Screen.CHANNELS)
            Control.STOP -> stop()
        }
    }

    private fun pause(paused: Boolean) {
        if (tv.playing == null)
            return
        if (!paused && player.ended)
            player.seek(0.0)
        tv.pause(paused)
        if (screen == Screen.LIVE || screen == Screen.CONTROLS)
            showControls(Control.PLAY)
    }

    private fun skip(seconds: Double) {
        if (!timeline || (screen != Screen.LIVE && screen != Screen.CONTROLS))
            return
        player.skip(seconds)
        showControls(if (seconds < 0) Control.BACK else Control.AHEAD)
    }

    private fun stop() {
        val file = tv.playing is PlayerTarget.File
        cancel(TUNE)
        pending = null
        if (player.paused)
            tv.pause(false)
        tv.closePlayer()
        if (file && (screen == Screen.CHANNELS || wantedScreen == Screen.LIVE))
            wantedScreen = Screen.RECORDINGS
    }

    /** The record key: the programme chosen in the guide, else what plays. */
    private fun record() {
        if (screen == Screen.GUIDE) {
            chosenEvent()?.let { toggleRecording(it) }
        } else if (tv.playing is PlayerTarget.Live && pending == null) {
            val was = tv.status.recordingCurrent
            Core.toggleRecording()
            say(if (was) "Recording stopped" else "Recording ${tv.status.nowTitle.ifEmpty { tv.status.channelName }}")
        }
    }

    // --- Search ---

    fun search(text: String) {
        searchText = text
        foundAt = -1
        if (text.isBlank())
            showFound("", emptyList())
    }

    /** From the search screen, which asks the core. */
    fun showFound(text: String, channels: List<Channel>) {
        foundFor = text
        found = channels
    }

    /** From the keyboard's own button. */
    fun toFound() {
        if (found.isNotEmpty())
            foundAt = 0
    }

    private fun searchKey(key: Key) {
        val chosen = found.getOrNull(foundAt)
        when (key) {
            Key.UP -> if (foundAt > 0) foundAt-- else { foundAt = -1; keyboard++ }
            Key.DOWN -> foundAt = minOf(found.lastIndex, foundAt + 1)
            Key.LEFT -> openRail()
            Key.OK -> if (chosen != null) tune(chosen) else keyboard++
            Key.HOLD -> chosen?.let { channelMenu(it) }
            Key.RIGHT -> {}
        }
    }

    // --- Channel list ---

    /** The list "right" goes to, when there is more than one. */
    val nextView get() = if (tv.channelViews.size > 1) (tv.channelView + 1) % tv.channelViews.size else -1

    private fun channelsKey(key: Key) {
        val list = tv.channels
        when (key) {
            Key.UP -> if (list.isNotEmpty()) channelAt = (channelAt - 1).mod(list.size)
            Key.DOWN -> if (list.isNotEmpty()) channelAt = (channelAt + 1).mod(list.size)
            Key.LEFT -> openRail()
            Key.RIGHT -> if (nextView >= 0) {
                Core.setChannelView(nextView)
                channelAt = 0
            }
            Key.OK -> {
                val chosen = chosenChannel()
                when {
                    chosen == null -> if (tv.channelView == 0 && tv.currentServer != null) open(Screen.SCAN)
                    chosen.playable -> tune(chosen)
                    else -> say("${chosen.name} can't be played")
                }
            }
            Key.HOLD -> chosenChannel()?.let { channelMenu(it) }
        }
    }

    fun chosenChannel() = tv.channels.getOrNull(channelAt.coerceAtMost(tv.channels.lastIndex))

    private fun channelMenu(channel: Channel) {
        val lists = tv.favouriteLists
        if (lists.isEmpty()) {
            ask(Picker(channel.name, listOf("Add to favourites")) { tv.toggleFavourite(channel) })
            return
        }
        val options = lists.mapIndexed { i, name -> if (i in channel.favouriteLists) "Remove from $name" else "Add to $name" }
        ask(Picker(channel.name, options) { Core.setFavourite(channel.index, it, it !in channel.favouriteLists) })
    }

    // --- Guide ---

    fun chosenGuideChannel() = playable.let { it.getOrNull(guideRow.coerceAtMost(it.lastIndex)) }

    fun chosenEvent(): GuideEvent? = events[chosenGuideChannel()?.index]?.firstOrNull { it.at(guideTime) }

    private fun guideKey(key: Key) {
        val now = System.currentTimeMillis()
        val list = events[chosenGuideChannel()?.index].orEmpty()
        val chosen = chosenEvent()
        when (key) {
            Key.UP -> guideRow = maxOf(0, guideRow.coerceAtMost(playable.lastIndex) - 1)
            Key.DOWN -> guideRow = minOf(maxOf(0, playable.lastIndex), guideRow + 1)
            Key.RIGHT -> {
                val from = chosen?.endMs?.toLong() ?: (guideTime + 1)
                list.firstOrNull { it.startMs >= from }?.let { guideTime = it.startMs.toLong() }
            }
            Key.LEFT -> {
                val from = chosen?.startMs?.toLong() ?: guideTime
                if (from <= now) {
                    openRail()
                } else {
                    val before = list.lastOrNull { it.endMs <= from && it.endMs > now }
                    guideTime = maxOf(before?.startMs?.toLong() ?: now, now)
                }
            }
            Key.OK -> when {
                chosen == null || chosen.at(now) -> chosenGuideChannel()?.let { tune(it) }
                chosen.startMs > now -> toggleRecording(chosen)
            }
            Key.HOLD -> chosen?.let { toggleRecording(it) }
        }
        if (guideTime < guideStart)
            guideStart = halfHour(guideTime)
        else if (guideTime >= guideStart + GUIDE_SPAN - HALF_HOUR)
            guideStart = halfHour(guideTime) - HALF_HOUR
    }

    /** The recording planned or running for a programme. */
    fun planned(event: GuideEvent): Recording? {
        val inside = event.startMs + 60_000
        return tv.recordings.firstOrNull {
            (it.state == "scheduled" || it.state == "recording") && it.channelName == event.channelName &&
                it.startMs <= inside && inside < it.endMs
        }
    }

    private fun toggleRecording(event: GuideEvent) {
        val plan = planned(event)
        when {
            plan == null -> when {
                !Core.recordEvent(event) -> say("“${event.title}” can't be recorded")
                event.at(System.currentTimeMillis()) -> say("Recording ${event.title}")
                tv.recordsWhileClosed -> say("Will record ${event.title}")
                else -> askRecordWhileClosed()
            }
            plan.state == "recording" -> {
                Core.stopRecording(plan.id)
                say("Recording stopped")
            }
            else -> {
                Core.removeRecording(plan.id, false)
                say("Won't record ${event.title}")
            }
        }
    }

    private fun askRecordWhileClosed() =
        ask(Picker("Record with QSatIP closed?", listOf("Allow", "Not now"),
            text = "Android asks you to allow alarms for QSatIP. Without it, QSatIP has to be open when a recording starts.") {
            if (it == 0 && !tv.askRecordWhileClosed())
                say("This TV has no setting for it")
        })

    private fun halfHour(time: Long) = time - time % HALF_HOUR

    // --- Recordings ---

    fun groups() = listOf(
        RecordingGroup("Recording now", tv.recordings.filter { it.state == "recording" }),
        RecordingGroup("Recorded", tv.recordings.filter { it.state != "recording" && it.state != "scheduled" }),
        RecordingGroup("Planned", tv.recordings.filter { it.state == "scheduled" }),
    ).filter { it.recordings.isNotEmpty() }

    fun chosenRecording(): Recording? = groups().let { groups ->
        groups.getOrNull(groupAt.coerceAtMost(groups.lastIndex))?.recordings?.let {
            it[recordingAt.coerceAtMost(it.lastIndex)]
        }
    }

    private fun recordingsKey(key: Key) {
        val groups = groups()
        val chosen = chosenRecording()
        if (chosen == null) {
            if (key == Key.LEFT) openRail()
            return
        }
        // Some may have gone since the last key.
        groupAt = groupAt.coerceAtMost(groups.lastIndex)
        recordingAt = recordingAt.coerceAtMost(groups[groupAt].recordings.lastIndex)
        when (key) {
            Key.UP, Key.DOWN -> {
                val to = (groupAt + if (key == Key.UP) -1 else 1).coerceIn(groups.indices)
                if (to != groupAt) {
                    groupAt = to
                    recordingAt = 0
                }
            }
            Key.LEFT -> if (recordingAt == 0) openRail() else recordingAt--
            Key.RIGHT -> recordingAt = minOf(groups[groupAt].recordings.lastIndex, recordingAt + 1)
            Key.OK -> if (chosen.playable) play(chosen) else recordingMenu(chosen)
            Key.HOLD -> recordingMenu(chosen)
        }
    }

    private fun play(recording: Recording) {
        if (!File(recording.file).exists()) {
            say("The recording isn't there. Is its drive connected?")
            return
        }
        if (player.paused)
            tv.pause(false)
        tv.play(recording)
        wantedScreen = Screen.LIVE
        showControls(Control.PLAY)
    }

    private fun recordingMenu(r: Recording) {
        val copying = Export.job
        if (copying?.id == r.id) {
            ask(Picker(r.title, listOf(if (copying.moving) "Stop moving" else "Stop copying")) { Export.stop() })
            return
        }
        val answers = buildList<Pair<String, () -> Unit>> {
            if (r.playable) add("Play" to { play(r) })
            when (r.state) {
                "recording" -> add("Stop recording" to { Core.stopRecording(r.id) })
                "scheduled" -> add("Don't record" to { Core.removeRecording(r.id, false) })
                else -> {
                    if (r.state != "done" && r.endMs > System.currentTimeMillis())
                        add("Try again" to { Core.retryRecording(r.id) })
                    if (r.files.isNotEmpty()) {
                        add("Copy to…" to { copy(r, false) })
                        add("Copy as MP4…" to { copyAsMp4(r) })
                        add("Move to…" to { copy(r, true) })
                    }
                    add("Rename…" to { renaming = r })
                    add("Delete" to { confirmDelete(r) })
                }
            }
        }
        ask(Picker(r.title, answers.map { it.first }, text = r.error) { answers[it].second() })
    }

    private fun copy(r: Recording, move: Boolean) {
        val others = tv.storages.filter { !r.file.startsWith("${it.folder}/") }
        when {
            Export.job != null -> say("Another recording is being copied")
            others.isEmpty() -> say("Connect a USB drive first")
            else -> ask(Picker(if (move) "Move to" else "Copy to", others.map(::describe), text = r.title) {
                tv.copy(r, others[it], move) { result -> say(result) }
            })
        }
    }

    private fun copyAsMp4(r: Recording) {
        // QSatIP doesn't play MP4, so it is only for taking along.
        val drives = tv.storages.filter { it.name.isNotEmpty() }
        when {
            Export.job != null -> say("Another recording is being copied")
            drives.isEmpty() -> say("Connect a USB drive first")
            else -> ask(Picker("Copy as MP4 to", drives.map(::describe), text = "For phones, computers and other players.") {
                tv.copyAsMp4(r, drives[it]) { result -> say(result) }
            })
        }
    }

    fun rename(r: Recording, name: String) {
        if (name.isNotBlank() && name.trim() != r.title && !Core.renameRecording(r.id, name))
            say("There is already a recording with this name")
    }

    private fun confirmDelete(r: Recording) =
        ask(Picker("Delete “${r.title}”?", listOf("Keep", "Delete recording"), text = "The file is deleted as well.") {
            if (it == 1) Core.removeRecording(r.id, true)
        })

    // --- Settings ---

    fun settings() = buildList {
        add(Setting("Server", tv.currentServer?.name ?: "None found") {
            val servers = tv.servers
            ask(Picker("Server", servers.map { it.name } + "Add a server…", tv.status.currentServer) {
                if (it < servers.size) Core.selectServer(it) else addingServer = true
            })
        })
        if (tv.manualServers.isNotEmpty())
            add(Setting("Servers added by hand", tv.manualServers.joinToString()) {
                val addresses = tv.manualServers
                ask(Picker("Remove a server", addresses) { Core.removeManualServer(addresses[it]) })
            })
        if (tv.currentServer != null)
            add(Setting("Search for channels", "Finds what the antenna or cable receives") { open(Screen.SCAN) })
        add(Setting("Channels from the server", "Read its list again") {
            val load = {
                Core.importServerList()
                say("Reading the server's channels")
            }
            if (Core.askForOrder())
                ask(Picker("Channels from the server", listOf("Keep my order", "Use the server's order")) {
                    tv.changeChannelOrder(it + 1)
                    load()
                })
            else
                load()
        })
        if (tv.channelOrder != 0)
            choice("Channel order", listOf("My order", "Server's order"), tv.channelOrder - 1,
                "Used when the server's list is read again.") { tv.changeChannelOrder(it + 1) }
        if (tv.guideUpdate.running)
            add(Setting("Updating the guide, ${(tv.guideUpdate.progress * 100).toInt()} %", "OK to stop") {
                Core.cancelGuideUpdate()
            })
        else
            add(Setting("Update the guide", "For all channels") {
                ask(Picker("Update the guide?", listOf("Update", "Not now"),
                    text = "This takes a few minutes. TV stops meanwhile.") { if (it == 0) tv.updateGuide() })
            })
        choice("Start with", startChoices, startWith) { startWith = it; settingsVersion++ }
        add(Setting("Channel logos", if (tv.logos.enabled) "On" else "Off") { Core.setLogosEnabled(!tv.logos.enabled) })
        val at = tv.storages.indexOfFirst { it.folder == tv.recordingFolder }
        add(Setting("Save recordings on", if (at < 0 && tv.recordingFolder.isNotEmpty())
            "Drive not connected, using the TV's storage" else tv.storages.getOrNull(at)?.let(::describe).orEmpty(),
            heading = "Recordings") {
            ask(Picker("Save recordings on", tv.storages.map(::describe), at,
                if (tv.storages.size > 1) "Recordings made so far stay where they are."
                else "Connect a USB drive to the TV to choose it here.") { tv.changeStorage(tv.storages[it]) })
        })
        val pads = (listOf(0, 1, 2, 3, 5, 10, 15, 20, 30) + tv.padBefore + tv.padAfter).distinct().sorted()
        choice("Start recordings early", pads.map { "$it min" }, pads.indexOf(tv.padBefore)) {
            tv.setPadding(pads[it], tv.padAfter)
        }
        choice("End recordings late", pads.map { "$it min" }, pads.indexOf(tv.padAfter)) {
            tv.setPadding(tv.padBefore, pads[it])
        }
        if (!tv.recordsWhileClosed)
            add(Setting("Record with QSatIP closed", "Not allowed yet") { askRecordWhileClosed() })
        val minutes = listOf(0, 15, 30, 60)
        choice("Pause and go back in live TV", minutes.map { if (it == 0) "Off" else "Up to $it min" },
            minutes.indexOf(tv.timeshiftMinutes).coerceAtLeast(0),
            "Uses part of the TV's free space. Applies from the next channel.", heading = "Advanced") { tv.changeTimeshift(minutes[it]) }
        choice("Receive via", listOf("RTP over UDP", "RTP over TCP", "HTTP"), tv.transport,
            "Try another one when the picture often breaks up. Applies from the next channel.") { tv.changeTransport(it) }
        add(Setting("Licenses", "GPL-3.0-or-later, and the parts from elsewhere", heading = "About") { wantedScreen = Screen.LICENSES })
    }

    private fun describe(storage: Storage) =
        "${storage.name.ifEmpty { "TV's own storage" }}, ${"%.1f".format(storage.free / 1e9)} GB free"

    /** Read by the settings screen, as this class keeps some settings itself. */
    var settingsVersion by mutableIntStateOf(0)
        private set

    private fun MutableList<Setting>.choice(
        name: String, values: List<String>, selected: Int, text: String = "", heading: String = "",
        onPick: (Int) -> Unit,
    ) = add(Setting(name, values.getOrElse(selected) { "" }, heading) { ask(Picker(name, values, selected, text, onPick)) })

    private fun settingsKey(key: Key) {
        val list = settings()
        settingAt = settingAt.coerceAtMost(list.lastIndex)
        when (key) {
            Key.UP -> settingAt = maxOf(0, settingAt - 1)
            Key.DOWN -> settingAt = minOf(list.lastIndex, settingAt + 1)
            Key.LEFT -> openRail()
            Key.OK -> list[settingAt].onOk()
            else -> {}
        }
    }

    // --- Channel search ---

    /** Before the search: the settings, while it runs: what can be done with it. */
    fun scanSettings(): List<Setting> {
        val scan = tv.scan
        val found = scan.tvCount + scan.radioCount
        if (scan.hasResult && !scan.running)
            return listOf(
                Setting("Save $found channels", if (tv.channels.isEmpty()) "" else "Your order, names and favourites stay") {
                    Core.saveScan()
                    open(Screen.CHANNELS)
                },
                Setting("Discard", "The channel list stays as it is") { confirmDiscard() },
            )
        if (scan.running)
            return listOf(
                Setting(if (scan.detecting) "Detecting satellites, ${(scan.progress * 100).toInt()} %" else "Stop the search",
                    if (scan.detecting) "OK to stop" else "You can use other apps meanwhile") { Core.cancelScan() })
        val form = tv.scanForm
        return buildList {
            if (form.systems.isNotEmpty())
                choice("Reception", form.systems.map { ScanForm.systemName(it) }, form.systems.indexOf(form.system)) {
                    form.chooseSystem(form.systems[it])
                }
            when (form.system) {
                "dvbt", "dvbc" -> tablesSettings(form)
                "dvbs" -> satelliteSettings(form)
            }
            val options = form.options
            if (form.systems.isNotEmpty())
                add(Setting("Start", if (options != null) "TV stops meanwhile" else
                    if (form.system == "dvbs" && !form.ownTransponder) "Choose the satellite first" else "Enter the numbers first") {
                    if (options != null) {
                        scanAt = 0
                        tv.startSearch(options)
                    }
                })
        }
    }

    private fun MutableList<Setting>.tablesSettings(form: ScanForm) {
        val cable = form.system == "dvbc"
        choice("Country", listOf(if (cable) "Other: enter a frequency" else "Any: search all channels") +
            form.countries.map { it.name }, form.countries.indexOfFirst { it.value == form.country } + 1) {
            form.chooseCountry(if (it == 0) "" else form.countries[it - 1].value)
        }
        if (form.country.isNotEmpty()) {
            choice(if (cable) "Provider" else "Region", form.regions.map { it.name },
                form.regions.indexOfFirst { it.value == form.region }) { form.region = form.regions[it].value }
        } else if (cable) {
            number("Frequency", "MHz, such as 346", form.frequency, "All") { form.frequency = it }
            number("Symbol rate", "kSym/s", form.symbolRate) { form.symbolRate = it }
            choice("Modulation", ScanForm.modulations.map { it.uppercase() }, form.modulation) { form.modulation = it }
        } else {
            add(Setting("VHF (band III)", if (form.vhf) "Included" else "Not included") { form.vhf = !form.vhf })
        }
    }

    private fun MutableList<Setting>.satelliteSettings(form: ScanForm) {
        val inputs = form.antenna.size
        add(Setting("Input", "${form.input + 1} of $inputs") {
            val names = form.antenna.indices.map { "${it + 1}: ${form.satellite(it) ?: "not set"}" }
            val more = listOf("Add an input") + if (inputs > 1) listOf("Remove the last input") else emptyList()
            ask(Picker("Input", names + more, form.input,
                "Set up on the server. Usually 1 to 4 are DiSEqC A to D, and a single LNB is input 1.") {
                when {
                    it < inputs -> form.input = it
                    it == inputs -> { form.setInputs(inputs + 1); form.input = inputs }
                    else -> form.setInputs(inputs - 1)
                }
            })
        })
        val at = form.antenna.getOrNull(form.input)?.takeIf { it.used }?.orbital
        choice("Satellite on input ${form.input + 1}", listOf("Not set") + form.positions.map { "${it.name}  ${it.satellites}" },
            form.positions.indexOfFirst { it.orbital == at } + 1) {
            form.setSatellite(form.input, form.positions.getOrNull(it - 1))
        }
        add(Setting("Detect satellites", "Tries every input. TV stops meanwhile") { scanAt = 0; tv.detectSatellites() })
        choice("Start from", listOf("The satellite's known transponders", "A transponder I enter"), if (form.ownTransponder) 1 else 0) {
            form.ownTransponder = it == 1
        }
        if (form.ownTransponder) {
            number("Frequency", "MHz, such as 11494", form.frequency) { form.frequency = it }
            choice("Polarisation", listOf("Horizontal", "Vertical"), if (form.vertical) 1 else 0) { form.vertical = it == 1 }
            number("Symbol rate", "kSym/s", form.symbolRate) { form.symbolRate = it }
        }
    }

    private fun MutableList<Setting>.number(
        name: String, unit: String, value: String, empty: String = "Not set", onDone: (String) -> Unit,
    ) = add(Setting(name, value.ifBlank { empty }) { asking = NumberQuestion(name, unit, value, onDone) })

    /** Detecting satellites changes the inputs. */
    fun scanChanged() {
        tv.scanForm.offer(tv.scan.systems)
        tv.scanForm.readAntenna()
    }

    private fun scanKey(key: Key) {
        val list = scanSettings()
        scanAt = scanAt.coerceIn(0, maxOf(0, list.lastIndex))
        when (key) {
            Key.UP -> scanAt = maxOf(0, scanAt - 1)
            Key.DOWN -> scanAt = minOf(maxOf(0, list.lastIndex), scanAt + 1)
            Key.LEFT -> if (!scanning) back()
            Key.OK -> list.getOrNull(scanAt)?.onOk()
            else -> {}
        }
    }

    private fun confirmStop() =
        ask(Picker("Stop the search?", listOf("Keep searching", "Stop"), text = "Press Home to use other apps while it runs.") {
            if (it == 1) Core.cancelScan()
        })

    private fun confirmDiscard() =
        ask(Picker("Discard the channels found?", listOf("Keep", "Discard"), text = "The channel list stays as it is.") {
            if (it == 1) {
                Core.discardScan()
                scanAt = 0
                wantedScreen = Screen.SCAN
            }
        })

    // --- Timers ---

    private fun later(timer: Any, ms: Long, run: () -> Unit) {
        cancel(timer)
        main.postDelayed(run, timer, ms)
    }

    private fun cancel(timer: Any) = main.removeCallbacksAndMessages(timer)

    fun release() = main.removeCallbacksAndMessages(null)

    private companion object {
        /** The keys a running channel search leaves. */
        val scanKeys = setOf(KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_DPAD_LEFT,
            KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER,
            KeyEvent.KEYCODE_NUMPAD_ENTER, KeyEvent.KEYCODE_BUTTON_A)
        val BANNER = Any()
        val NOTE = Any()
        val DIGITS = Any()
        val TUNE = Any()
    }
}

fun GuideEvent.at(time: Long) = startMs <= time && time < endMs
