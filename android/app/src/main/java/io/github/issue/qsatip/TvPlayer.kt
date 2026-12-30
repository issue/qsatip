// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.content.Context
import android.graphics.Bitmap
import android.graphics.SurfaceTexture
import android.os.Handler
import android.os.Looper
import android.view.Surface
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableDoubleStateOf
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.core.os.LocaleListCompat
import java.io.File
import java.util.Locale

enum class PlayerMode { NONE, LIVE, TIMESHIFT, FILE }

/** One sound track of what plays. */
data class AudioTrack(val index: Int, val title: String)

/** DVB subtitles, or a teletext subtitle page. [language] is like "deu", empty when unknown. */
data class SubtitleTrack(val id: Int, val language: String, val title: String)

/** DVB subtitles: [bitmap] goes at [left], [top] on a canvas of [width] by [height] that covers the picture. */
class SubtitlePicture(val width: Int, val height: Int, val left: Int, val top: Int, val bitmap: Bitmap)

/** A line of teletext subtitles; colour as teletext numbers them, 1 red to 7 white. */
data class SubtitleLine(val text: String, val colour: Int)

/**
 * The app's player, in native code: FFmpeg reads, MediaCodec decodes where the phone can and
 * FFmpeg where it can't, and AAudio plays the sound. Pictures go to the texture given with
 * [setTexture].
 */
class TvPlayer(private val context: Context) {
    private val main = Handler(Looper.getMainLooper())
    private var handle = nativeCreate()
    // A recording plays; streams of live TV are not for it.
    private var file = false

    /** Minutes of live TV kept to go back in; 0 turns timeshift off. Applies from the next channel. */
    var timeshiftMinutes = 30

    var mode by mutableStateOf(PlayerMode.NONE)
        private set
    /** On a timeline in seconds: a file from its start; timeshift from the oldest second kept. */
    var position by mutableDoubleStateOf(0.0)
        private set
    var duration by mutableDoubleStateOf(0.0)
        private set
    /** Timeshift is at most a few seconds behind live. */
    var atLiveEdge by mutableStateOf(true)
        private set

    /** True once the picture or, for radio, the sound has started. */
    var showing by mutableStateOf(false)
        private set
    var paused by mutableStateOf(false)
        private set
    /** The picture's width over its height, with its pixel aspect; 0 before the first picture. */
    var aspect by mutableFloatStateOf(0f)
        private set
    var audioTracks by mutableStateOf(listOf<AudioTrack>())
        private set
    var selectedAudio by mutableIntStateOf(-1)
        private set
    /** A recording played to its end. */
    var ended by mutableStateOf(false)
        private set
    var subtitleTracks by mutableStateOf(listOf<SubtitleTrack>())
        private set
    /** The track shown; -1 while they are off. */
    var selectedSubtitles by mutableIntStateOf(-1)
        private set
    /** What shows over the picture now: a DVB picture or teletext lines, or neither. */
    var subtitlePicture by mutableStateOf<SubtitlePicture?>(null)
        private set
    var subtitleLines by mutableStateOf(listOf<SubtitleLine>())
        private set

    /** Subtitles in this language come on by themselves, like "deu"; empty for none. */
    var subtitleLanguage = ""
        set(value) {
            field = value
            nativeSelectSubtitles(handle, -2, value)
        }

    init {
        Core.setStreamListener { if (!file) restart() }
    }

    private var texture: SurfaceTexture? = null
    private var surface: Surface? = null

    fun setTexture(texture: SurfaceTexture?) {
        this.texture = texture
        renewSurface()
    }

    // Once drawn on by the CPU, a surface can't take MediaCodec's pictures: each
    // playback gets a new one on the same texture, once the one before has stopped
    // drawing.
    private fun renewSurface() {
        val old = surface
        surface = texture?.let { Surface(it) }
        nativeSetSurface(handle, surface)
        old?.release()
    }

    /** Starts over on the core's current stream, after a zap or a reconnect. */
    fun restart() {
        reset()
        file = false
        val capacity = ringCapacity()
        val ring = File(context.cacheDir, "timeshift.ts").path
        nativeStop(handle)
        renewSurface()
        if (nativePlayLive(handle, languages(), ring, capacity))
            begin(if (capacity > 0) PlayerMode.TIMESHIFT else PlayerMode.LIVE)
    }

    /** A recording, from the start; growing while it still records. */
    fun playFile(path: String, growing: Boolean) {
        reset()
        file = true
        nativeStop(handle)
        renewSurface()
        if (nativePlayFile(handle, path, growing, languages()))
            begin(PlayerMode.FILE)
    }

    fun stop() {
        file = false
        nativeStop(handle)
        reset()
    }

    fun seek(to: Double) {
        nativeSeek(handle, to)
        position = to
        ended = false
    }

    fun skip(seconds: Double) = seek((position + seconds).coerceIn(0.0, maxOf(0.0, duration)))

    fun goLive() {
        nativeGoLive(handle)
        position = duration
        atLiveEdge = true
    }

    private fun begin(mode: PlayerMode) {
        this.mode = mode
        atLiveEdge = mode == PlayerMode.TIMESHIFT
        if (mode != PlayerMode.LIVE)
            main.post(progress)
    }

    private val progress = object : Runnable {
        override fun run() {
            if (mode == PlayerMode.NONE || mode == PlayerMode.LIVE || handle == 0L)
                return
            val p = nativeProgress(handle)
            position = p[0]
            duration = p[1]
            atLiveEdge = p[2] != 0.0
            ended = p[3] != 0.0
            main.postDelayed(this, 500)
        }
    }

    // About 16 Mbit/s, at most a quarter of the free space.
    private fun ringCapacity(): Long {
        if (timeshiftMinutes <= 0)
            return 0
        val wanted = timeshiftMinutes * 60L * 2 * 1024 * 1024
        val capacity = minOf(wanted, context.cacheDir.usableSpace / 4)
        return if (capacity >= 64L * 1024 * 1024) capacity else 0
    }

    fun pause(paused: Boolean) {
        this.paused = paused
        nativeSetPaused(handle, paused)
    }

    /** While a page plays its own sound. */
    fun mute(muted: Boolean) = nativeSetMuted(handle, muted)

    fun selectAudio(track: AudioTrack) = nativeSelectAudio(handle, track.index)

    /** null turns them off. The language is kept for the next channels. */
    fun selectSubtitles(track: SubtitleTrack?) {
        subtitleLanguage = track?.language ?: ""
        nativeSelectSubtitles(handle, track?.id ?: -1, subtitleLanguage)
    }

    /** Off while nothing shows the picture: only the sound plays, and nothing is decoded for it. */
    fun showVideo(on: Boolean) {
        if (on == videoOn)
            return
        videoOn = on
        // Back on, the decoder gets a surface no one has drawn on.
        if (on)
            renewSurface()
        nativeSetVideo(handle, on)
    }

    private var videoOn = true

    fun release() {
        Core.setStreamListener(null)
        nativeRelease(handle)
        handle = 0
    }

    private fun reset() {
        main.removeCallbacks(progress)
        mode = PlayerMode.NONE
        position = 0.0
        duration = 0.0
        atLiveEdge = true
        showing = false
        ended = false
        aspect = 0f
        audioTracks = emptyList()
        selectedAudio = -1
        subtitleTracks = emptyList()
        selectedSubtitles = -1
        subtitlePicture = null
        subtitleLines = emptyList()
    }

    // The phone's languages as DVB writes them, like "deu".
    private fun languages(): String {
        val list = LocaleListCompat.getAdjustedDefault()
        return (0 until list.size()).mapNotNull {
            runCatching { list[it]?.isO3Language }.getOrNull()?.takeIf { code -> code.isNotEmpty() }
        }.distinct().joinToString(",")
    }

    // Called from the player's threads.

    @Suppress("unused")
    private fun onVideoSize(width: Int, height: Int) {
        main.post { aspect = if (height > 0) width.toFloat() / height else 0f }
    }

    @Suppress("unused")
    private fun onStarted(info: String) {
        main.post { showing = true }
        // From here, so the main thread doesn't wait for the core.
        if (!file)
            Core.videoStarted(info)
    }

    @Suppress("unused")
    private fun onEnded() {
        main.post { if (file) ended = true }
    }

    @Suppress("unused")
    private fun onAudioTracks(indexes: IntArray, languages: Array<String>, details: Array<String>, selected: Int) {
        val tracks = indexes.indices.map { i ->
            val name = languages[i].takeIf { it.isNotEmpty() }
                ?.let { Locale.forLanguageTag(it).displayLanguage.replaceFirstChar { c -> c.titlecase() } }
                ?.takeIf { it.isNotEmpty() && it != languages[i] }
                ?: "Track ${i + 1}"
            AudioTrack(indexes[i], listOf(name, details[i]).filter { it.isNotEmpty() }.joinToString(" · "))
        }
        main.post {
            audioTracks = tracks
            selectedAudio = selected
        }
    }

    @Suppress("unused")
    private fun onSubtitleTracks(ids: IntArray, languages: Array<String>, hearing: BooleanArray, pages: IntArray, selected: Int) {
        val tracks = ids.indices.map { i ->
            val name = languageName(languages[i]) ?: "Subtitles ${i + 1}"
            val parts = mutableListOf(name)
            if (hearing[i])
                parts += "for the hard of hearing"
            parts += if (pages[i] != 0) "Teletext ${pages[i].toString(16)}" else "DVB"
            SubtitleTrack(ids[i], languages[i], parts.joinToString(" · "))
        }
        main.post {
            subtitleTracks = tracks
            selectedSubtitles = selected
        }
    }

    // On the player's drawing thread, at the subtitle's time.
    @Suppress("unused")
    private fun onSubtitle(width: Int, height: Int, left: Int, top: Int, w: Int, h: Int, pixels: IntArray?,
                           lines: Array<String>, colours: IntArray) {
        val picture = pixels?.let {
            SubtitlePicture(width, height, left, top, Bitmap.createBitmap(it, w, h, Bitmap.Config.ARGB_8888))
        }
        val text = lines.indices.map { SubtitleLine(lines[it], colours[it]) }
        main.post {
            subtitlePicture = picture
            subtitleLines = text
        }
    }

    private fun languageName(code: String) = code.takeIf { it.isNotEmpty() }
        ?.let { Locale.forLanguageTag(it).displayLanguage.replaceFirstChar { c -> c.titlecase() } }
        ?.takeIf { it.isNotEmpty() && it != code }

    private external fun nativeCreate(): Long
    private external fun nativeRelease(handle: Long)
    private external fun nativeSetSurface(handle: Long, surface: Surface?)
    private external fun nativePlayLive(handle: Long, languages: String, ring: String, capacity: Long): Boolean
    private external fun nativePlayFile(handle: Long, path: String, growing: Boolean, languages: String): Boolean
    private external fun nativeStop(handle: Long)
    private external fun nativeSetMuted(handle: Long, muted: Boolean)
    private external fun nativeSetPaused(handle: Long, paused: Boolean)
    private external fun nativeSelectAudio(handle: Long, index: Int)
    private external fun nativeSetVideo(handle: Long, on: Boolean)
    private external fun nativeSelectSubtitles(handle: Long, id: Int, language: String)
    private external fun nativeProgress(handle: Long): DoubleArray
    private external fun nativeSeek(handle: Long, position: Double)
    private external fun nativeGoLive(handle: Long)
}
