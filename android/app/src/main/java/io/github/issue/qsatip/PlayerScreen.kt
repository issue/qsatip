// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Forward30
import androidx.compose.material.icons.filled.Replay
import androidx.compose.material.icons.filled.Replay10
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.FiberManualRecord
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.SignalCellularAlt
import androidx.compose.material.icons.filled.Stop
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.SliderState
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import android.graphics.SurfaceTexture
import android.view.TextureView
import kotlinx.coroutines.delay
import java.text.DateFormat
import java.util.Date

private val Glass = Color(0x99000000)

@Composable
fun PlayerScreen(tv: TvState, player: TvPlayer, target: PlayerTarget, pictureInPicture: Boolean) {
    var controls by remember { mutableStateOf(true) }
    // Bumped by every touch, so the controls stay while in use.
    var touched by remember { mutableIntStateOf(0) }
    LaunchedEffect(controls, touched) {
        if (controls) {
            delay(4000)
            controls = false
        }
    }
    val touch: () -> Unit = { touched++ }
    val live = target is PlayerTarget.Live

    Box(
        Modifier.fillMaxSize().background(Color.Black)
            .clickable(MutableInteractionSource(), indication = null) { controls = !controls },
    ) {
        val aspect = player.aspect
        // A TextureView draws with the other views; a SurfaceView would be hidden
        // behind this screen's background.
        AndroidView(
            factory = { context ->
                TextureView(context).apply {
                    surfaceTextureListener = object : TextureView.SurfaceTextureListener {
                        override fun onSurfaceTextureAvailable(texture: SurfaceTexture, width: Int, height: Int) {
                            player.setTexture(texture)
                        }
                        override fun onSurfaceTextureSizeChanged(texture: SurfaceTexture, width: Int, height: Int) {}
                        override fun onSurfaceTextureDestroyed(texture: SurfaceTexture): Boolean {
                            player.setTexture(null)
                            return true
                        }
                        override fun onSurfaceTextureUpdated(texture: SurfaceTexture) {}
                    }
                }
            },
            modifier = Modifier.align(Alignment.Center)
                .then(if (aspect > 0) Modifier.aspectRatio(aspect) else Modifier.size(1.dp)),
        )
        if (!player.showing) {
            Column(Modifier.align(Alignment.Center), horizontalAlignment = Alignment.CenterHorizontally) {
                CircularProgressIndicator(color = Color.White)
                if (live && tv.status.message.isNotEmpty() && !pictureInPicture) {
                    Spacer(Modifier.height(12.dp))
                    Text(tv.status.message, color = Color.White.copy(alpha = 0.8f), style = MaterialTheme.typography.bodyMedium)
                }
            }
        }
        // The small window has the system's controls.
        AnimatedVisibility(controls && !pictureInPicture, Modifier.fillMaxSize(), enter = fadeIn(), exit = fadeOut()) {
            Column(Modifier.fillMaxSize().safeDrawingPadding().padding(12.dp)) {
                Row(
                    Modifier.fillMaxWidth().background(Glass, RoundedCornerShape(20.dp)).padding(12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Column(Modifier.weight(1f)) {
                        Text(playingTitle(tv, target), color = Color.White, style = MaterialTheme.typography.titleMedium,
                            maxLines = 1, overflow = TextOverflow.Ellipsis)
                        val subtitle = playingSubtitle(tv, target)
                        if (subtitle.isNotEmpty())
                            Text(subtitle, color = Color.White.copy(alpha = 0.7f), style = MaterialTheme.typography.bodyMedium,
                                maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    if (live) {
                        val recording = tv.status.recordingCurrent
                        RoundButton(if (recording) Icons.Filled.Stop else Icons.Filled.FiberManualRecord,
                            if (recording) "Stop recording" else "Record",
                            tint = if (recording) Color(0xFFFF5252) else Color.White) {
                            Core.toggleRecording(); touch()
                        }
                    }
                    RoundButton(Icons.Filled.Close, "Close") { tv.closePlayer() }
                }
                Spacer(Modifier.weight(1f))
                val timeline = (player.mode == PlayerMode.TIMESHIFT || player.mode == PlayerMode.FILE) &&
                    player.duration > 0
                if (timeline) {
                    Timeline(player, touch)
                    Spacer(Modifier.height(8.dp))
                }
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(16.dp, Alignment.CenterHorizontally),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    if (timeline)
                        RoundButton(Icons.Filled.Replay10, "Back 10 seconds", size = 56) { player.skip(-10.0); touch() }
                    RoundButton(
                        when {
                            player.ended -> Icons.Filled.Replay
                            player.paused -> Icons.Filled.PlayArrow
                            else -> Icons.Filled.Pause
                        },
                        if (player.paused || player.ended) "Play" else "Pause", size = 56,
                    ) {
                        if (player.ended) {
                            player.seek(0.0)
                            tv.pause(false)
                        } else {
                            tv.pause(!player.paused)
                        }
                        touch()
                    }
                    if (timeline)
                        RoundButton(Icons.Filled.Forward30, "Ahead 30 seconds", size = 56,
                            enabled = !(player.mode == PlayerMode.TIMESHIFT && player.atLiveEdge)) {
                            player.skip(30.0); touch()
                        }
                    if (player.audioTracks.size > 1)
                        AudioMenu(player, touch)
                    if (live && tv.status.hasSignal) {
                        Row(
                            Modifier.background(Glass, CircleShape).padding(horizontal = 14.dp, vertical = 10.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Icon(Icons.Filled.SignalCellularAlt, null, Modifier.size(16.dp), tint = Color.White)
                            Text(" ${tv.status.signalLevel} %", color = Color.White, style = MaterialTheme.typography.labelMedium)
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun RoundButton(
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    label: String,
    size: Int = 44,
    tint: Color = Color.White,
    enabled: Boolean = true,
    onClick: () -> Unit,
) {
    IconButton(onClick, Modifier.size(size.dp).background(Glass, CircleShape), enabled = enabled) {
        Icon(icon, label, tint = if (enabled) tint else tint.copy(alpha = 0.4f))
    }
}

/** For timeshift the right end is live; for a recording its end. */
@Composable
private fun Timeline(player: TvPlayer, touch: () -> Unit) {
    // While the slider is dragged: where it is.
    var scrubbing by remember { mutableStateOf<Float?>(null) }
    val at = scrubbing?.toDouble() ?: player.position
    Column(Modifier.fillMaxWidth().background(Glass, RoundedCornerShape(20.dp)).padding(horizontal = 16.dp, vertical = 8.dp)) {
        val range = 0f..maxOf(player.duration.toFloat(), 1f)
        val slider = remember(range) { SliderState(at.toFloat(), trackRange = range) }
        slider.value = at.toFloat()
        Slider(
            state = slider,
            onValueChange = { scrubbing = it; touch() },
            onValueChangeFinished = {
                scrubbing?.let { player.seek(it.toDouble()) }
                scrubbing = null
            },
            colors = SliderDefaults.colors(thumbColor = Color.White, activeTrackColor = Color.White),
        )
        Row(verticalAlignment = Alignment.CenterVertically) {
            val style = MaterialTheme.typography.labelMedium
            if (player.mode == PlayerMode.TIMESHIFT) {
                Text("−" + time(player.duration - at), color = Color.White, style = style)
                Spacer(Modifier.weight(1f))
                TextButton({ player.goLive(); touch() }, enabled = !player.atLiveEdge) {
                    Icon(Icons.Filled.FiberManualRecord, null, Modifier.size(10.dp),
                        tint = if (player.atLiveEdge) Color(0xFFFF5252) else Color.White)
                    Text(" Live", color = if (player.atLiveEdge) Color(0xFFFF5252) else Color.White, style = style)
                }
            } else {
                Text(time(at), color = Color.White, style = style)
                Spacer(Modifier.weight(1f))
                Text(time(player.duration), color = Color.White, style = style)
            }
        }
    }
}

private fun time(seconds: Double): String {
    val s = maxOf(0L, Math.round(seconds))
    return if (s >= 3600) "%d:%02d:%02d".format(s / 3600, s / 60 % 60, s % 60) else "%d:%02d".format(s / 60, s % 60)
}

fun playingTitle(tv: TvState, target: PlayerTarget) = when (target) {
    is PlayerTarget.File -> target.recording.title
    is PlayerTarget.Live -> tv.status.channelName.ifEmpty { target.channel.name }
}

fun playingSubtitle(tv: TvState, target: PlayerTarget) = when (target) {
    is PlayerTarget.File -> target.recording.channelName + " · " +
        DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(target.recording.startMs.toLong()))
    is PlayerTarget.Live -> tv.status.nowTitle
}

@Composable
private fun AudioMenu(player: TvPlayer, touch: () -> Unit) {
    var open by remember { mutableStateOf(false) }
    Box {
        RoundButton(Icons.Filled.GraphicEq, "Sound", size = 56) { open = true; touch() }
        DropdownMenu(open, { open = false }) {
            player.audioTracks.forEach { track ->
                DropdownMenuItem(
                    text = { Text(track.title) },
                    trailingIcon = { if (track.index == player.selectedAudio) Icon(Icons.Filled.Check, null) },
                    onClick = { player.selectAudio(track); open = false },
                )
            }
        }
    }
}
