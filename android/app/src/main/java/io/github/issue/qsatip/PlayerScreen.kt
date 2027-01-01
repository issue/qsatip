// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.calculateZoom
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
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
import androidx.compose.material.icons.filled.Subtitles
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
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.PointerInputScope
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.sp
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
    // Counts the open menus and the dragged slider.
    var inUse by remember { mutableIntStateOf(0) }
    val keep = inUse > 0 || (player.paused && !player.ended)
    LaunchedEffect(controls, touched, keep) {
        if (controls && !keep) {
            delay(4000)
            controls = false
        }
    }
    val touch: () -> Unit = { touched++ }
    val use: (Boolean) -> Unit = { inUse += if (it) 1 else -1 }
    val live = target is PlayerTarget.Live
    var screen by remember { mutableStateOf(IntSize.Zero) }

    Box(
        Modifier.fillMaxSize().background(Color.Black)
            .onSizeChanged { screen = it }
            .clickable(MutableInteractionSource(), indication = null) { controls = !controls }
            .pointerInput(tv) { detectPinch { tv.chooseFillScreen(it) } },
    ) {
        val aspect = player.aspect
        val fill = tv.fillScreen && !pictureInPicture && aspect > 0 && screen.width > screen.height
        val screenAspect = if (screen.height > 0) screen.width.toFloat() / screen.height else 1f
        val zoom by animateFloatAsState(
            if (fill) maxOf(screenAspect / aspect, aspect / screenAspect) else 1f, label = "zoom")
        TvPicture(player, zoom, Modifier.align(Alignment.Center))
        // Before the first picture, or while no data comes and the picture stands still.
        if (!player.showing || (live && tv.status.dataMissing)) {
            Column(Modifier.align(Alignment.Center), horizontalAlignment = Alignment.CenterHorizontally) {
                CircularProgressIndicator(color = Color.White)
                if (live && tv.status.message.isNotEmpty() && !pictureInPicture) {
                    Spacer(Modifier.height(12.dp))
                    Text(tv.status.message, color = Color.White.copy(alpha = 0.8f), style = MaterialTheme.typography.bodyMedium)
                }
            }
        }
        if (tv.offerHttp && !controls && !pictureInPicture)
            HttpOffer(tv, Modifier.align(Alignment.TopCenter).safeDrawingPadding().padding(12.dp))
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
                    // The signal, in the top bar: the row at the bottom has no room left.
                    if (live && tv.status.hasSignal) {
                        Row(Modifier.padding(horizontal = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                            Icon(Icons.Filled.SignalCellularAlt, null, Modifier.size(16.dp), tint = Color.White)
                            Text(" ${tv.status.signalLevel} %", color = Color.White, style = MaterialTheme.typography.labelMedium)
                        }
                    }
                    if (live) {
                        val recording = tv.status.recordingCurrent
                        RoundButton(if (recording) Icons.Filled.Stop else Icons.Filled.FiberManualRecord,
                            if (recording) tr(R.string.stop_recording) else tr(R.string.record),
                            tint = if (recording) Color(0xFFFF5252) else Color.White) {
                            Core.toggleRecording(); touch()
                        }
                    }
                    RoundButton(Icons.Filled.Close, tr(R.string.close)) { tv.closePlayer() }
                }
                if (tv.offerHttp) {
                    Spacer(Modifier.height(8.dp))
                    HttpOffer(tv)
                }
                Spacer(Modifier.weight(1f))
                val timeline = (player.mode == PlayerMode.TIMESHIFT || player.mode == PlayerMode.FILE) &&
                    player.duration > 0
                if (timeline) {
                    Timeline(player, touch, use)
                    Spacer(Modifier.height(8.dp))
                }
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(16.dp, Alignment.CenterHorizontally),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    if (timeline)
                        RoundButton(Icons.Filled.Replay10, tr(R.string.back_10_seconds), size = 56) { player.skip(-10.0); touch() }
                    RoundButton(
                        when {
                            player.ended -> Icons.Filled.Replay
                            player.paused -> Icons.Filled.PlayArrow
                            else -> Icons.Filled.Pause
                        },
                        if (player.paused || player.ended) tr(R.string.play) else tr(R.string.pause), size = 56,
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
                        RoundButton(Icons.Filled.Forward30, tr(R.string.ahead_30_seconds), size = 56,
                            enabled = !(player.mode == PlayerMode.TIMESHIFT && player.atLiveEdge)) {
                            player.skip(30.0); touch()
                        }
                    if (player.audioTracks.size > 1)
                        AudioMenu(player, use)
                    if (player.subtitleTracks.isNotEmpty())
                        SubtitleMenu(tv, player, use)
                }
            }
        }
    }
}

@Composable
private fun HttpOffer(tv: TvState, modifier: Modifier = Modifier) {
    Column(modifier.fillMaxWidth().background(Glass, RoundedCornerShape(20.dp)).padding(start = 16.dp, top = 12.dp, end = 8.dp)) {
        Text(tr(R.string.is_the_picture_breaking_up_http), color = Color.White,
            style = MaterialTheme.typography.bodyMedium)
        Row(Modifier.align(Alignment.End)) {
            TextButton({ tv.declineHttp() }) { Text(tr(R.string.not_now), color = Color.White.copy(alpha = 0.7f)) }
            TextButton({ tv.useHttp() }) { Text(tr(R.string.use_http), color = Color.White) }
        }
    }
}

/** The picture, and the subtitles over it. */
@Composable
internal fun TvPicture(player: TvPlayer, zoom: Float, modifier: Modifier = Modifier) {
    val aspect = player.aspect
    // Unseen until its shape is known, but as large, or the first picture shows out of place.
    Box(modifier.aspectRatio(if (aspect > 0) aspect else 16f / 9).alpha(if (aspect > 0) 1f else 0f)) {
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
            modifier = Modifier.fillMaxSize().graphicsLayer { scaleX = zoom; scaleY = zoom },
        )
        // Not zoomed, so they stay on the screen.
        Subtitles(player)
    }
}

/** Calls [onPinch] with true once two fingers move apart, with false once they move together. */
private suspend fun PointerInputScope.detectPinch(onPinch: (Boolean) -> Unit) = awaitEachGesture {
    awaitFirstDown(requireUnconsumed = false)
    var zoom = 1f
    do {
        val event = awaitPointerEvent()
        if (event.changes.count { it.pressed } > 1) {
            zoom *= event.calculateZoom()
            if (zoom > 1.1f || zoom < 0.9f) {
                onPinch(zoom > 1f)
                zoom = 1f
            }
            // Not a tap for the controls.
            event.changes.forEach { it.consume() }
        }
    } while (event.changes.any { it.pressed })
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
private fun Timeline(player: TvPlayer, touch: () -> Unit, use: (Boolean) -> Unit) {
    // While the slider is dragged: where it is.
    var scrubbing by remember { mutableStateOf<Float?>(null) }
    if (scrubbing != null) InUse(use)
    val at = scrubbing?.toDouble() ?: player.position
    Column(Modifier.fillMaxWidth().background(Glass, RoundedCornerShape(20.dp)).padding(horizontal = 16.dp, vertical = 8.dp)) {
        val range = 0f..maxOf(player.duration.toFloat(), 1f)
        val slider = remember(range) { SliderState(at.toFloat(), trackRange = range) }
        slider.value = at.toFloat()
        Slider(
            state = slider,
            onValueChange = { scrubbing = it },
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
                    Text(tr(R.string.live), color = if (player.atLiveEdge) Color(0xFFFF5252) else Color.White, style = style)
                }
            } else {
                Text(time(at), color = Color.White, style = style)
                Spacer(Modifier.weight(1f))
                Text(time(player.duration), color = Color.White, style = style)
            }
        }
    }
}

internal fun time(seconds: Double): String {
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

/** Keeps the controls from hiding for as long as it is shown. */
@Composable
private fun InUse(use: (Boolean) -> Unit) = DisposableEffect(Unit) {
    use(true)
    onDispose { use(false) }
}

@Composable
private fun SubtitleMenu(tv: TvState, player: TvPlayer, use: (Boolean) -> Unit) {
    var open by remember { mutableStateOf(false) }
    if (open) InUse(use)
    Box {
        RoundButton(Icons.Filled.Subtitles, tr(R.string.subtitles), size = 56) { open = true }
        DropdownMenu(open, { open = false }) {
            DropdownMenuItem(
                text = { Text(tr(R.string.off)) },
                trailingIcon = { if (player.selectedSubtitles < 0) Icon(Icons.Filled.Check, null) },
                onClick = { tv.selectSubtitles(null); open = false },
            )
            player.subtitleTracks.forEach { track ->
                DropdownMenuItem(
                    text = { Text(track.title) },
                    trailingIcon = { if (track.id == player.selectedSubtitles) Icon(Icons.Filled.Check, null) },
                    onClick = { tv.selectSubtitles(track); open = false },
                )
            }
        }
    }
}

// Teletext's colours, 0 black to 7 white.
private val TeletextColours = listOf(
    Color.Black, Color(0xFFFF4040), Color(0xFF40FF40), Color(0xFFFFFF40),
    Color(0xFF6060FF), Color(0xFFFF40FF), Color(0xFF40FFFF), Color.White,
)

/** DVB subtitles drawn on the picture's canvas; teletext lines at the bottom. */
@Composable
private fun Subtitles(player: TvPlayer) {
    val picture = player.subtitlePicture
    if (picture != null) {
        val image = remember(picture) { picture.bitmap.asImageBitmap() }
        Canvas(Modifier.fillMaxSize()) {
            val sx = size.width / picture.width
            val sy = size.height / picture.height
            drawImage(image,
                dstOffset = IntOffset((picture.left * sx).toInt(), (picture.top * sy).toInt()),
                dstSize = IntSize((picture.bitmap.width * sx).toInt(), (picture.bitmap.height * sy).toInt()))
        }
    }
    val lines = player.subtitleLines
    if (lines.isEmpty())
        return
    BoxWithConstraints(Modifier.fillMaxSize()) {
        // About as big as on a TV: a line is a twentieth of the picture.
        val size = (maxHeight.value / 20).coerceAtLeast(12f).sp
        Column(Modifier.align(Alignment.BottomCenter).padding(bottom = maxHeight / 14),
            horizontalAlignment = Alignment.CenterHorizontally) {
            lines.forEach { line ->
                Text(line.text, color = TeletextColours.getOrElse(line.colour) { Color.White },
                    fontSize = size, fontWeight = FontWeight.Medium, textAlign = TextAlign.Center,
                    modifier = Modifier.background(Color.Black.copy(alpha = 0.75f)).padding(horizontal = 6.dp))
            }
        }
    }
}

@Composable
private fun AudioMenu(player: TvPlayer, use: (Boolean) -> Unit) {
    var open by remember { mutableStateOf(false) }
    if (open) InUse(use)
    Box {
        RoundButton(Icons.Filled.GraphicEq, tr(R.string.sound), size = 56) { open = true }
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
