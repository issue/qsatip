// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.os.Handler
import android.os.Looper
import android.view.Surface
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.core.os.LocaleListCompat
import java.util.Locale

/** One sound track of what plays. */
data class AudioTrack(val index: Int, val title: String)

/**
 * The app's player, in native code: FFmpeg reads and decodes, with MediaCodec where the
 * phone can, and AAudio plays the sound. Pictures go to the surface given with [setSurface].
 */
class TvPlayer {
    private val main = Handler(Looper.getMainLooper())
    private var handle = nativeCreate()
    // A recording plays; streams of live TV are not for it.
    private var file = false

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

    init {
        Core.setStreamListener { if (!file) restart() }
    }

    fun setSurface(surface: Surface?) = nativeSetSurface(handle, surface)

    /** Starts over on the core's current stream, after a zap or a reconnect. */
    fun restart() {
        reset()
        file = false
        nativePlayLive(handle, languages())
    }

    /** A recording, from the start; growing while it still records. */
    fun playFile(path: String, growing: Boolean) {
        reset()
        file = true
        nativePlayFile(handle, path, growing, languages())
    }

    fun stop() {
        file = false
        nativeStop(handle)
        reset()
    }

    fun pause(paused: Boolean) {
        this.paused = paused
        nativeSetPaused(handle, paused)
    }

    fun selectAudio(track: AudioTrack) = nativeSelectAudio(handle, track.index)

    fun release() {
        Core.setStreamListener(null)
        nativeRelease(handle)
        handle = 0
    }

    private fun reset() {
        showing = false
        ended = false
        aspect = 0f
        audioTracks = emptyList()
        selectedAudio = -1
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
        main.post {
            showing = true
            if (!file)
                Core.videoStarted(info)
        }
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

    private external fun nativeCreate(): Long
    private external fun nativeRelease(handle: Long)
    private external fun nativeSetSurface(handle: Long, surface: Surface?)
    private external fun nativePlayLive(handle: Long, languages: String): Boolean
    private external fun nativePlayFile(handle: Long, path: String, growing: Boolean, languages: String): Boolean
    private external fun nativeStop(handle: Long)
    private external fun nativeSetPaused(handle: Long, paused: Boolean)
    private external fun nativeSelectAudio(handle: Long, index: Int)
}
