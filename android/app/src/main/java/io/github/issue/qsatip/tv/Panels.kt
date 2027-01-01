// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip.tv

import android.text.format.Formatter
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.FiberManualRecord
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Schedule
import androidx.compose.material.icons.filled.Warning
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.issue.qsatip.EmptyState
import io.github.issue.qsatip.R
import io.github.issue.qsatip.Recording
import io.github.issue.qsatip.TvState
import io.github.issue.qsatip.playable
import io.github.issue.qsatip.tr
import java.text.DateFormat
import java.util.Date

@Composable
internal fun RecordingCards(tv: TvState, ui: TvUi) {
    Box(Modifier.fillMaxSize().background(Color(0xE60A0D13)).padding(start = Left - 8.dp, top = 27.dp)) {
        val chosen = ui.chosenRecording()
        if (chosen == null) {
            EmptyState(tr(R.string.no_recordings), tr(R.string.press_ok_while_watching_to_record))
            return@Box
        }
        val groups = ui.groups()
        val groupAt = ui.groupAt.coerceAtMost(groups.lastIndex)
        val at = ui.recordingAt.coerceAtMost(groups[groupAt].recordings.lastIndex)
        Column {
            Header(chosen, tv.storageOf(chosen)?.let { it.name.ifEmpty { tr(R.string.tvs_own_storage) } }, tv.recordsWhileClosed, Modifier.height(168.dp).padding(start = 8.dp, end = Edge))
            val rows = rememberLazyListState()
            Follow(rows, groupAt, before = 0)
            LazyColumn(state = rows, verticalArrangement = Arrangement.spacedBy(16.dp),
                contentPadding = PaddingValues(bottom = 27.dp)) {
                itemsIndexed(groups, key = { _, g -> g.title }) { i, group ->
                    Column {
                        Line(group.title, Light, 16.sp, FontWeight.Medium, Modifier.padding(start = 8.dp, bottom = 6.dp))
                        val cards = rememberLazyListState()
                        Follow(cards, if (i == groupAt) at else 0, before = 1)
                        LazyRow(state = cards, horizontalArrangement = Arrangement.spacedBy(8.dp),
                            contentPadding = PaddingValues(end = Edge)) {
                            itemsIndexed(group.recordings, key = { _, r -> r.id }) { j, r ->
                                Card(r, i == groupAt && j == at && !ui.railOpen)
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun Header(r: Recording, place: String?, recordsWhileClosed: Boolean, modifier: Modifier) {
    val context = LocalContext.current
    Column(modifier, verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Text(r.title, color = Light, fontSize = 28.sp, lineHeight = 32.sp, fontWeight = FontWeight.Medium, maxLines = 1,
            overflow = TextOverflow.Ellipsis)
        val minutes = ((r.endMs - r.startMs) / 60000).toInt()
        Line(listOfNotNull(r.channelName, day(r), if (minutes > 0) "$minutes min" else null,
            if (r.bytes > 0) Formatter.formatShortFileSize(context, r.bytes.toLong()) else null, place).joinToString(" · "), Soft, 14.sp)
        val problem = r.error.isNotEmpty() && r.state != "done"
        val text = if (problem) r.error else r.description
        if (text.isNotEmpty())
            Text(text, color = if (problem) Red else Soft, fontSize = 14.sp, lineHeight = 19.sp, maxLines = 3,
                overflow = TextOverflow.Ellipsis)
        Line(when {
            r.playable -> tr(R.string.ok_to_play_hold_ok_for)
            r.state == "scheduled" && recordsWhileClosed -> tr(R.string.ok_to_cancel)
            r.state == "scheduled" -> tr(R.string.ok_to_cancel_qsatip_has_to)
            else -> tr(R.string.ok_for_more)
        }, Hint, 14.sp, FontWeight.Medium)
    }
}

@Composable
private fun Card(r: Recording, chosen: Boolean) {
    val shape = RoundedCornerShape(12.dp)
    // The frame has its own room, so the cards don't move.
    Box(Modifier.size(200.dp, 112.dp).then(if (chosen) Modifier.border(3.dp, Light, shape) else Modifier).padding(6.dp)) {
        Column(Modifier.fillMaxSize().background(Color(if (chosen) 0xFF35507E else 0xFF25324A), RoundedCornerShape(8.dp))
            .padding(12.dp)) {
            val (icon, tint) = when (r.state) {
                "recording" -> Icons.Filled.FiberManualRecord to Red
                "scheduled" -> Icons.Filled.Schedule to Soft
                "done" -> Icons.Filled.PlayArrow to Light
                else -> Icons.Filled.Warning to Color(0xFFE08A00)
            }
            Icon(icon, null, Modifier.size(18.dp), tint = tint)
            Spacer(Modifier.weight(1f))
            Text(r.title, color = Light, fontSize = 15.sp, lineHeight = 18.sp, fontWeight = FontWeight.Medium, maxLines = 2,
                overflow = TextOverflow.Ellipsis)
            Line(day(r), Soft, 12.sp)
        }
    }
}

private fun day(r: Recording): String =
    DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(r.startMs.toLong()))

/** At the right, so the picture stays in view. */
@Composable
internal fun SettingsPanel(ui: TvUi) {
    ui.settingsVersion
    val context = LocalContext.current
    val version = context.packageManager.getPackageInfo(context.packageName, 0).versionName
    SidePanel(tr(R.string.settings), "QSatIP $version") { SettingRows(ui.settings(), ui.settingAt, !ui.railOpen) }
}

@Composable
private fun SidePanel(title: String, detail: String, content: @Composable () -> Unit) {
    Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.4f))) {
        Column(Modifier.align(Alignment.CenterEnd).fillMaxHeight().width(430.dp).background(Color(0xFF171C26))
            .padding(start = 24.dp, end = Edge, top = 27.dp)) {
            Row(Modifier.padding(horizontal = 14.dp), verticalAlignment = Alignment.Bottom) {
                Line(title, Light, 21.sp, FontWeight.Medium, Modifier.weight(1f))
                Line(detail, Soft, 13.sp)
            }
            Spacer(Modifier.height(12.dp))
            content()
        }
    }
}

@Composable
private fun SettingRows(settings: List<Setting>, at: Int, active: Boolean) {
    val list = rememberLazyListState()
    Follow(list, at)
    LazyColumn(state = list, verticalArrangement = Arrangement.spacedBy(4.dp), contentPadding = PaddingValues(bottom = 27.dp)) {
        itemsIndexed(settings) { i, setting ->
            if (setting.heading.isNotEmpty())
                Line(setting.heading, Hint, 13.sp, FontWeight.Medium, Modifier.padding(start = 14.dp, top = 14.dp, bottom = 6.dp))
            FocusRow(active && i == at.coerceAtMost(settings.lastIndex), false, 52.dp) { colour ->
                Column {
                    Line(setting.name, colour, 15.sp, FontWeight.Medium)
                    if (setting.value.isNotEmpty())
                        Line(setting.value, colour.copy(alpha = 0.78f), 13.sp)
                }
            }
        }
    }
}

/** What to search for channels with. */
@Composable
internal fun ScanPanel(tv: TvState, ui: TvUi) {
    SidePanel(tr(R.string.search_for_channels), tv.currentServer?.name.orEmpty()) {
        val text = if (tv.scan.status.isNotEmpty()) tv.scan.status else tv.scanForm.explanation
        Text(text, Modifier.padding(horizontal = 14.dp).padding(bottom = 12.dp), color = Soft, fontSize = 14.sp, lineHeight = 19.sp)
        SettingRows(ui.scanSettings(), ui.scanAt, true)
    }
}

/** The channels as they are found. */
@Composable
internal fun ScanFound(tv: TvState, ui: TvUi) {
    val scan = tv.scan
    Row(Modifier.fillMaxSize().background(Dark).padding(horizontal = Edge, vertical = 27.dp),
        horizontalArrangement = Arrangement.spacedBy(40.dp)) {
        Column(Modifier.width(380.dp)) {
            Line(if (scan.running) tr(R.string.searching_for_channels) else tr(R.string.channels_found), Light, 28.sp, FontWeight.Medium,
                Modifier.padding(horizontal = 14.dp))
            Spacer(Modifier.height(10.dp))
            Line(tr(R.string.x_tv_x_radio_on_x, scan.tvCount, scan.radioCount, scan.transponderCount), Soft, 15.sp,
                modifier = Modifier.padding(horizontal = 14.dp))
            Spacer(Modifier.height(16.dp))
            Bar(scan.progress, Modifier.fillMaxWidth().padding(horizontal = 14.dp), height = 4.dp)
            Spacer(Modifier.height(10.dp))
            Line(scan.status, Soft, 14.sp, modifier = Modifier.padding(horizontal = 14.dp))
            if (scan.running) {
                Spacer(Modifier.height(16.dp))
                val reported = scan.signalLevel > 0 || scan.signalQuality > 0
                SignalBar(tr(R.string.signal), scan.signalLevel, scan.locked, reported)
                Spacer(Modifier.height(8.dp))
                SignalBar(tr(R.string.quality), scan.signalQuality, scan.locked, reported)
            }
            Spacer(Modifier.height(24.dp))
            SettingRows(ui.scanSettings(), ui.scanAt, true)
        }
        LazyVerticalGrid(GridCells.Fixed(2), Modifier.fillMaxSize(), userScrollEnabled = false,
            horizontalArrangement = Arrangement.spacedBy(20.dp)) {
            // The newest first; more than fit are only counted.
            items(scan.found.take(40)) { Line(it, Light, 15.sp, modifier = Modifier.padding(vertical = 7.dp)) }
        }
    }
}

/** Green once the tuner has locked. */
@Composable
private fun SignalBar(name: String, percent: Int, locked: Boolean, reported: Boolean) {
    Row(Modifier.fillMaxWidth().padding(horizontal = 14.dp), verticalAlignment = Alignment.CenterVertically) {
        Line(name, Soft, 14.sp, modifier = Modifier.width(70.dp))
        Bar(percent / 100.0, Modifier.weight(1f), if (locked) Color(0xFF5CB85C) else Color(0xFFE0A030), 5.dp)
        Text(if (reported) "$percent %" else "–", Modifier.width(56.dp), color = Light, fontSize = 14.sp,
            textAlign = TextAlign.End, maxLines = 1)
    }
}
