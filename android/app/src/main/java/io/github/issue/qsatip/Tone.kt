// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import kotlin.concurrent.thread
import kotlin.math.PI
import kotlin.math.max
import kotlin.math.sin

/** Beeps higher and faster the better the signal is, without pauses once the satellite is found. */
class Tone {
    private companion object {
        const val RATE = 44100
        const val BEEP = RATE * 9 / 100
        const val CHUNK = RATE / 50
        // Slow enough not to click.
        const val FADE = 1f / 200
    }

    @Volatile private var level = 0
    @Volatile private var steady = false
    @Volatile private var on = false
    @Volatile private var running = true

    private val worker = thread(name = "tone") { play() }

    /** [level] in percent. */
    fun set(level: Int, steady: Boolean, on: Boolean) {
        this.level = level
        this.steady = steady
        this.on = on
    }

    fun release() {
        running = false
        worker.join(500)
    }

    private fun play() {
        val smallest = AudioTrack.getMinBufferSize(RATE, AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT)
        val track = runCatching {
            AudioTrack.Builder()
                .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).build())
                .setAudioFormat(AudioFormat.Builder().setSampleRate(RATE)
                    .setChannelMask(AudioFormat.CHANNEL_OUT_MONO).setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
                .setBufferSizeInBytes(max(smallest, CHUNK * 4))
                .build()
        }.getOrNull() ?: return
        val samples = ShortArray(CHUNK)
        var angle = 0.0
        var volume = 0f
        var place = 0
        track.play()
        while (running) {
            val step = 2 * PI * (200 + 9 * level) / RATE
            val period = RATE * (900 - 8 * level) / 1000
            for (i in samples.indices) {
                val sounds = on && (steady || place < BEEP)
                volume = (volume + if (sounds) FADE else -FADE).coerceIn(0f, 1f)
                samples[i] = (sin(angle) * volume * 12000).toInt().toShort()
                angle = (angle + step) % (2 * PI)
                if (++place >= period)
                    place = 0
            }
            if (track.write(samples, 0, samples.size) < 0)
                break
        }
        track.release()
    }
}
