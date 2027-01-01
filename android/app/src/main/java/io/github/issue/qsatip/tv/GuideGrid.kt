// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip.tv

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.FiberManualRecord
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.issue.qsatip.Channel
import io.github.issue.qsatip.ChannelBadge
import io.github.issue.qsatip.EmptyState
import io.github.issue.qsatip.R
import io.github.issue.qsatip.TvState
import io.github.issue.qsatip.tr
import kotlinx.coroutines.delay

private const val ROWS = 6
private val Names = 144.dp

/** Channels down, time across. */
@Composable
internal fun GuideGrid(tv: TvState, ui: TvUi) {
    val channels = ui.playable
    var now by remember { mutableLongStateOf(System.currentTimeMillis()) }
    LaunchedEffect(Unit) {
        while (true) {
            delay(15_000)
            now = System.currentTimeMillis()
        }
    }
    Box(Modifier.fillMaxSize().background(Color(0xF00A0D13)).padding(start = Left, end = Edge, top = 27.dp, bottom = 20.dp)) {
        if (channels.isEmpty()) {
            EmptyState(tr(R.string.no_channels), tr(R.string.the_guide_shows_the_channels_of))
            return@Box
        }
        val row = ui.guideRow.coerceAtMost(channels.lastIndex)
        val top = (row - 3).coerceIn(0, maxOf(0, channels.size - ROWS))
        val shown = channels.subList(top, minOf(channels.size, top + ROWS))
        LoadEvents(tv, ui, shown.map { it.index })
        Column {
            Header(ui, channels[row], now, Modifier.height(160.dp))
            Row(Modifier.padding(start = Names).height(24.dp)) {
                for (i in 0 until (GUIDE_SPAN / HALF_HOUR).toInt())
                    Line(clock((ui.guideStart + i * HALF_HOUR).toDouble()), Soft, 14.sp, modifier = Modifier.weight(1f))
            }
            Box {
                Column(verticalArrangement = Arrangement.spacedBy(5.dp)) {
                    shown.forEachIndexed { i, channel ->
                        GuideRow(ui, channel, top + i == row && !ui.railOpen, now)
                    }
                }
                // Where the time is now.
                val at = (now - ui.guideStart).toFloat() / GUIDE_SPAN
                if (at in 0f..1f)
                    BoxWithConstraints(Modifier.padding(start = Names).fillMaxWidth()) {
                        Box(Modifier.offset(x = maxWidth * at).width(2.dp).height(50.dp * shown.size - 5.dp).background(Red))
                    }
            }
        }
    }
}

@Composable
private fun Header(ui: TvUi, channel: Channel, now: Long, modifier: Modifier) {
    val event = ui.chosenEvent()
    Column(modifier, verticalArrangement = Arrangement.spacedBy(5.dp)) {
        Line(listOfNotNull(channel.name, event?.day).joinToString(" · "), Soft, 14.sp)
        Line(event?.title ?: tr(R.string.no_programme_known), Light, 25.sp, FontWeight.Medium)
        if (event == null) {
            Line(tr(R.string.ok_to_watch), Hint, 14.sp, FontWeight.Medium)
            return@Column
        }
        Line(listOf(event.timeText, "${event.minutes} min", event.genre).filter { it.isNotEmpty() }.joinToString(" · "), Soft, 14.sp)
        val text = event.longText.ifEmpty { event.shortText }
        if (text.isNotEmpty())
            Text(text, color = Soft, fontSize = 14.sp, lineHeight = 18.sp, maxLines = 2, overflow = TextOverflow.Ellipsis)
        val planned = ui.planned(event) != null
        Line(when {
            event.at(now) -> if (planned) tr(R.string.being_recorded_ok_to_watch_hold) else tr(R.string.ok_to_watch_hold_ok_to)
            planned -> tr(R.string.will_be_recorded_ok_to_cancel)
            else -> tr(R.string.ok_to_record)
        }, Hint, 14.sp, FontWeight.Medium)
    }
}

@Composable
private fun GuideRow(ui: TvUi, channel: Channel, chosen: Boolean, now: Long) {
    Row(Modifier.fillMaxWidth().height(45.dp), verticalAlignment = Alignment.CenterVertically) {
        ChannelBadge(channel, Modifier.size(40.dp, 30.dp))
        Spacer(Modifier.width(9.dp))
        Line(channel.name, if (chosen) Light else Soft, 14.sp, modifier = Modifier.width(Names - 57.dp))
        Spacer(Modifier.width(8.dp))
        BoxWithConstraints(Modifier.weight(1f).fillMaxHeight().clip(RoundedCornerShape(8.dp))) {
            val start = ui.guideStart
            val events = ui.events[channel.index].orEmpty().filter { it.endMs > start && it.startMs < start + GUIDE_SPAN }
            if (events.isEmpty())
                Cell(tr(R.string.no_programme_known), chosen, false, false, Modifier.fillMaxSize())
            events.forEach { event ->
                val from = ((event.startMs - start) / GUIDE_SPAN).toFloat().coerceIn(0f, 1f)
                val to = ((event.endMs - start) / GUIDE_SPAN).toFloat().coerceIn(0f, 1f)
                Cell(event.title, chosen && event.at(ui.guideTime), event.at(now), ui.planned(event) != null,
                    Modifier.offset(x = maxWidth * from).width((maxWidth * (to - from) - 4.dp).coerceAtLeast(2.dp)).fillMaxHeight())
            }
        }
    }
}

@Composable
private fun Cell(title: String, chosen: Boolean, running: Boolean, planned: Boolean, modifier: Modifier) {
    Row(
        modifier.clip(RoundedCornerShape(8.dp))
            .background(if (chosen) Light else if (running) Color(0xFF2C3A52) else Color(0xFF1B212C)),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Spacer(Modifier.width(10.dp))
        if (planned)
            Icon(Icons.Filled.FiberManualRecord, null, Modifier.padding(end = 5.dp).size(11.dp), tint = Red)
        Line(title, if (chosen) Dark else if (running) Light else Soft, 14.sp, FontWeight.Medium, Modifier.weight(1f))
        Spacer(Modifier.width(6.dp))
    }
}
