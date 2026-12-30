// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip.tv

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.List
import androidx.compose.material.icons.filled.CalendarMonth
import androidx.compose.material.icons.filled.FiberManualRecord
import androidx.compose.material.icons.filled.Forward30
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Replay
import androidx.compose.material.icons.filled.Replay10
import androidx.compose.material.icons.filled.SkipNext
import androidx.compose.material.icons.filled.Stop
import androidx.compose.material.icons.filled.Subtitles
import androidx.compose.material.icons.filled.Web
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.issue.qsatip.ChannelBadge
import io.github.issue.qsatip.PlayerMode
import io.github.issue.qsatip.PlayerTarget
import io.github.issue.qsatip.TvPicture
import io.github.issue.qsatip.TvPlayer
import io.github.issue.qsatip.TvState
import io.github.issue.qsatip.playingSubtitle
import io.github.issue.qsatip.playingTitle
import io.github.issue.qsatip.time
import kotlinx.coroutines.delay

/** The picture, and what lies over it while watching. */
@Composable
internal fun LiveScreen(tv: TvState, player: TvPlayer, ui: TvUi) {
    val target = tv.playing ?: return
    val live = target is PlayerTarget.Live
    val watching = ui.screen == Screen.LIVE || ui.screen == Screen.CONTROLS
    Box(Modifier.fillMaxSize()) {
        val page = ui.screen == Screen.PAGE
        PagePlace(if (page) ui.red.picture else Rect(0f, 0f, 1f, 1f)) {
            TvPicture(player, zoom = 1f, Modifier.align(Alignment.Center))
        }
        if (page) {
            if (ui.red.open) PageView(ui.red, Modifier.align(Alignment.Center))
            else CircularProgressIndicator(Modifier.align(Alignment.Center), color = Light)
        }
        if (target is PlayerTarget.Live && target.channel.radio)
            ui.channel?.let { ChannelBadge(it, Modifier.align(Alignment.Center).size(160.dp, 120.dp)) }
        if (watching && (!player.showing || ui.switching || (live && tv.status.dataMissing))) {
            Column(Modifier.align(Alignment.Center), horizontalAlignment = Alignment.CenterHorizontally) {
                CircularProgressIndicator(color = Light)
                if (live && !ui.switching && tv.status.message.isNotEmpty()) {
                    Spacer(Modifier.height(12.dp))
                    Line(tv.status.message, Soft, 16.sp)
                }
            }
        }
        val controls = ui.screen == Screen.CONTROLS
        AnimatedVisibility(watching && (controls || ui.banner || !player.showing), Modifier.align(Alignment.BottomStart),
            enter = fadeIn(), exit = fadeOut()) {
            Column(
                Modifier.fillMaxWidth().background(Brush.verticalGradient(listOf(Color.Transparent, Color(0xEB080A0F))))
                    .padding(start = Edge, end = Edge, top = 90.dp, bottom = 30.dp),
                verticalArrangement = Arrangement.spacedBy(20.dp),
            ) {
                if (live) LiveBanner(tv, ui) else FileBanner(tv, player, target)
                if (controls)
                    Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                        val list = ui.controls()
                        val chosen = if (ui.control in list) ui.control else list.first()
                        list.forEach { ControlButton(tv, player, it, it == chosen) }
                    }
            }
        }
        if (watching && live && tv.status.recordingCurrent && (controls || ui.banner))
            Row(Modifier.align(Alignment.TopStart).padding(start = Edge, top = 27.dp).clip(CircleShape)
                .background(Color(0xBF0C0F15)).padding(horizontal = 12.dp, vertical = 6.dp),
                verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Filled.FiberManualRecord, null, Modifier.size(12.dp), tint = Red)
                Line("  Recording", Light, 14.sp, FontWeight.Medium)
            }
        if (live)
            PageHint(ui.screen == Screen.LIVE && !ui.banner && !ui.switching && player.showing && tv.status.hasApplications,
                target, Modifier.align(Alignment.BottomEnd).padding(end = Edge, bottom = 40.dp))
        // A still picture that stands on purpose.
        if (watching && player.paused && !controls)
            Icon(Icons.Filled.Pause, "Paused", Modifier.align(Alignment.TopEnd).padding(end = Edge, top = 27.dp).size(32.dp),
                tint = Light.copy(alpha = 0.7f))
    }
}

/** Once per channel, for three seconds. */
@Composable
private fun PageHint(possible: Boolean, target: PlayerTarget, modifier: Modifier) {
    var shown by remember(target) { mutableStateOf(false) }
    LaunchedEffect(target, possible) {
        if (possible && !shown) {
            delay(3000)
            shown = true
        }
    }
    AnimatedVisibility(possible && !shown, modifier, enter = fadeIn(), exit = fadeOut()) {
        Row(Modifier.clip(CircleShape).background(Color(0xBF0C0F15)).padding(horizontal = 16.dp, vertical = 9.dp),
            verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.size(14.dp).background(Color(0xFFD02020), CircleShape))
            Line("  Press red for more", Light, 15.sp, FontWeight.Medium)
        }
    }
}

@Composable
private fun LiveBanner(tv: TvState, ui: TvUi) {
    val channel = ui.channel ?: return
    // The status is about the channel that plays; while skipping, the list knows more.
    val status = tv.status.takeIf { !ui.switching && it.currentChannel == channel.index }
    val title = status?.nowTitle ?: channel.nowTitle
    val progress = status?.nowProgress ?: channel.nowProgress
    Row(verticalAlignment = Alignment.Bottom, horizontalArrangement = Arrangement.spacedBy(20.dp)) {
        ChannelBadge(channel, Modifier.size(88.dp, 66.dp))
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Line(listOfNotNull(channel.number.takeIf { it > 0 }?.toString(), channel.name).joinToString(" · "), Soft, 15.sp)
            Line(title.ifEmpty { channel.name }, Light, 27.sp, FontWeight.Medium)
            if (title.isNotEmpty() && progress >= 0)
                Bar(progress, Modifier.fillMaxWidth().padding(top = 3.dp), height = 7.dp)
            val next = status?.nextTitle ?: channel.nextTitle
            if (!status?.nowTime.isNullOrEmpty() || next.isNotEmpty())
                Row {
                    Line(status?.nowTime ?: "", Soft, 14.sp, modifier = Modifier.weight(1f))
                    if (next.isNotEmpty())
                        Line("Next" + (status?.nextTime?.takeIf { it.isNotEmpty() }?.let { ", ${it.substringBefore("–")}" } ?: "") +
                            ": $next", Soft, 14.sp)
                }
        }
    }
}

@Composable
private fun FileBanner(tv: TvState, player: TvPlayer, target: PlayerTarget) {
    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Line(playingSubtitle(tv, target), Soft, 15.sp)
        Line(playingTitle(tv, target), Light, 27.sp, FontWeight.Medium)
        Bar(if (player.duration > 0) player.position / player.duration else 0.0,
            Modifier.fillMaxWidth().padding(top = 3.dp), height = 7.dp)
        Row {
            Line(time(player.position), Soft, 14.sp, modifier = Modifier.weight(1f))
            Line(time(player.duration), Soft, 14.sp)
        }
    }
}

@Composable
private fun ControlButton(tv: TvState, player: TvPlayer, control: Control, chosen: Boolean) {
    val recording = tv.status.recordingCurrent
    val (icon, label) = when (control) {
        Control.PLAY -> when {
            player.ended -> Icons.Filled.Replay to "Play again"
            player.paused -> Icons.Filled.PlayArrow to "Play"
            else -> Icons.Filled.Pause to "Pause"
        }
        Control.BACK -> Icons.Filled.Replay10 to "Back"
        Control.AHEAD -> Icons.Filled.Forward30 to "Ahead"
        Control.LIVE -> Icons.Filled.SkipNext to "Live"
        Control.RECORD -> if (recording) Icons.Filled.Stop to "Stop recording" else Icons.Filled.FiberManualRecord to "Record"
        Control.SOUND -> Icons.Filled.GraphicEq to "Sound"
        Control.SUBTITLES -> Icons.Filled.Subtitles to "Subtitles"
        Control.RED -> Icons.Filled.Web to "Red button"
        Control.GUIDE -> Icons.Filled.CalendarMonth to "Guide"
        Control.CHANNELS -> Icons.AutoMirrored.Filled.List to "Channels"
        Control.STOP -> Icons.Filled.Stop to "Stop"
    }
    val colour = if (chosen) Dark else Light
    // Only the chosen one says its name, so that all of them fit.
    Row(
        Modifier.height(44.dp).clip(CircleShape).background(if (chosen) Light else Color(0xD93C4454)).padding(horizontal = 12.dp),
        verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Icon(icon, label, Modifier.size(20.dp), tint = if (control == Control.RECORD || control == Control.RED) Red else colour)
        if (!chosen)
            return@Row
        val behind = control == Control.LIVE && player.mode == PlayerMode.TIMESHIFT
        Line(if (behind) "$label, ${time(player.duration - player.position)} behind" else label, colour, 14.sp, FontWeight.Medium)
    }
}
