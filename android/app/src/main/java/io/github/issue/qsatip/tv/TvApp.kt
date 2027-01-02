// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip.tv

import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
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
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.CalendarMonth
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.FiberManualRecord
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Tv
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.issue.qsatip.AddServer
import io.github.issue.qsatip.Core
import io.github.issue.qsatip.Export
import io.github.issue.qsatip.LicensesPage
import io.github.issue.qsatip.R
import io.github.issue.qsatip.TextPrompt
import io.github.issue.qsatip.TvPlayer
import io.github.issue.qsatip.TvState
import io.github.issue.qsatip.tr
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext

internal val Panel = Color(0xF712161E)
internal val Light = Color(0xFFF1F3F7)
internal val Dark = Color(0xFF12161E)
internal val Soft = Color(0xFFCCD3DF)
internal val Hint = Color(0xFFA9C8FB)
internal val Red = Color(0xFFFF5B50)

/** Room for the menu at the left, and the edge some TVs cut off. */
internal val Left = 84.dp
internal val Edge = 48.dp

private val colours = darkColorScheme(
    primary = Hint, background = Dark, surface = Dark, surfaceContainerHigh = Color(0xFF1C2330),
    onSurface = Light, onSurfaceVariant = Soft,
)

/** The whole app on a TV, for the remote. */
@Composable
fun TvApp(tv: TvState, player: TvPlayer, ui: TvUi) {
    MaterialTheme(colorScheme = colours) {
        BackHandler { ui.back() }
        LaunchedEffect(tv.channels) { ui.channelsChanged() }
        LaunchedEffect(tv.scan) { ui.scanChanged() }
        val screen = ui.screen
        LaunchedEffect(tv.offerHttp, screen == Screen.LIVE) { ui.offerHttp(tv.offerHttp && screen == Screen.LIVE) }
        Box(Modifier.fillMaxSize().background(if (tv.playing == null) Dark else Color.Black)) {
            if (tv.playing != null)
                LiveScreen(tv, player, ui)
            Fade(screen == Screen.SEARCH) { SearchPanel(tv, ui) }
            Fade(screen == Screen.CHANNELS) { ChannelsPanel(tv, ui) }
            Fade(screen == Screen.GUIDE) { GuideGrid(tv, ui) }
            Fade(screen == Screen.RECORDINGS) { RecordingCards(tv, ui) }
            Fade(screen == Screen.SETTINGS) { SettingsPanel(ui) }
            Fade(screen == Screen.SCAN) { if (ui.scanning) ScanFound(tv, ui) else ScanPanel(tv, ui) }
            if (screen in rail)
                Rail(ui)
            if (screen == Screen.LICENSES)
                Surface(Modifier.fillMaxSize()) { Box(Modifier.padding(Edge, 27.dp)) { LicensesPage { ui.back() } } }
            ui.picker?.let { PickerPanel(it, ui.pickerAt) }
            val copying = Export.job?.takeIf { screen == Screen.RECORDINGS && ui.picker == null }
                ?.let { val percent = (it.progress * 100).toInt(); if (it.moving) tr(R.string.moving_x_x, it.title, percent) else tr(R.string.copying_x_x, it.title, percent) }
            val note = ui.typed.ifEmpty { ui.note.ifEmpty { copying.orEmpty() } }
            if (note.isNotEmpty())
                Text(note, Modifier.align(Alignment.TopEnd).padding(top = 27.dp, end = Edge)
                    .background(Light, CircleShape).padding(horizontal = 18.dp, vertical = 10.dp),
                    color = Dark, fontSize = if (ui.digits.isEmpty()) 15.sp else 26.sp, fontWeight = FontWeight.Medium)
        }
        if (ui.addingServer)
            AddServer { ui.addingServer = false }
        ui.asking?.let { q ->
            TextPrompt(q.title, q.value, tr(R.string.ok), q.onDone, { ui.asking = null }, label = q.label, number = true)
        }
        ui.renaming?.let { r ->
            TextPrompt(tr(R.string.rename_recording), r.title, tr(R.string.rename), { ui.rename(r, it) }, { ui.renaming = null })
        }
    }
}

@Composable
private fun Fade(visible: Boolean, content: @Composable () -> Unit) =
    AnimatedVisibility(visible, Modifier.fillMaxSize(), enter = fadeIn(), exit = fadeOut()) { content() }

private val menu get() = listOf(
    tr(R.string.search) to Icons.Filled.Search,
    tr(R.string.live_tv) to Icons.Filled.Tv,
    tr(R.string.guide) to Icons.Filled.CalendarMonth,
    tr(R.string.recordings) to Icons.Filled.FiberManualRecord,
    tr(R.string.settings) to Icons.Filled.Settings,
)

/** The menu at the left: icons, with names once it is entered. */
@Composable
private fun Rail(ui: TvUi) {
    val open = ui.railOpen
    if (open)
        Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.5f)))
    Column(
        Modifier.fillMaxHeight().width(if (open) 220.dp else 76.dp)
            .background(if (open) Color(0xFF1C2330) else Color.Transparent)
            .padding(horizontal = 14.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterVertically),
    ) {
        menu.forEachIndexed { i, (name, icon) ->
            val chosen = open && i == ui.railAt
            val here = rail[i] == ui.screen
            Row(
                Modifier.then(if (open) Modifier.fillMaxWidth() else Modifier.width(48.dp)).height(44.dp).clip(CircleShape)
                    .background(if (chosen) Light else if (here) Color(0xFF2C3A52) else Color.Transparent)
                    .padding(horizontal = 13.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(14.dp),
            ) {
                val colour = if (chosen) Dark else if (here || open) Light else Soft
                Icon(icon, name, Modifier.size(22.dp), tint = colour)
                if (open)
                    Line(name, colour, 16.sp, FontWeight.Medium)
            }
        }
    }
}

@Composable
private fun PickerPanel(picker: Picker, at: Int) {
    Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.4f))) {
        Column(Modifier.align(Alignment.CenterEnd).fillMaxHeight().width(430.dp).background(Color(0xFF171C26))
            .padding(start = 24.dp, end = Edge, top = 27.dp, bottom = 27.dp)) {
            Text(picker.title, Modifier.padding(horizontal = 14.dp), color = Light, fontSize = 21.sp,
                fontWeight = FontWeight.Medium, maxLines = 3, overflow = TextOverflow.Ellipsis)
            if (picker.text.isNotEmpty())
                Text(picker.text, Modifier.padding(horizontal = 14.dp).padding(top = 6.dp), color = Soft, fontSize = 14.sp,
                    lineHeight = 19.sp)
            Spacer(Modifier.height(12.dp))
            val list = rememberLazyListState()
            Follow(list, at)
            LazyColumn(state = list, verticalArrangement = Arrangement.spacedBy(4.dp)) {
                itemsIndexed(picker.options) { i, option ->
                    FocusRow(i == at, false, 46.dp) { colour ->
                        Text(option, Modifier.weight(1f), color = colour, fontSize = 15.sp, maxLines = 2,
                            lineHeight = 18.sp, overflow = TextOverflow.Ellipsis)
                        if (i == picker.selected)
                            Icon(Icons.Filled.Check, null, Modifier.size(18.dp), tint = colour)
                    }
                }
            }
        }
    }
}

/** Keeps the chosen row in view, with some rows before it. */
@Composable
internal fun Follow(list: LazyListState, at: Int, before: Int = 3) {
    LaunchedEffect(at) {
        val to = maxOf(0, at - before)
        if (kotlin.math.abs(list.firstVisibleItemIndex - to) > 8) list.scrollToItem(to) else list.animateScrollToItem(to)
    }
}

/** A row that turns light while the remote is on it. */
@Composable
internal fun FocusRow(
    chosen: Boolean, marked: Boolean, height: Dp,
    content: @Composable androidx.compose.foundation.layout.RowScope.(Color) -> Unit,
) {
    Row(
        Modifier.fillMaxWidth().height(height).clip(RoundedCornerShape(10.dp))
            .background(if (chosen) Light else if (marked) Color(0xFF283142) else Color.Transparent)
            .padding(horizontal = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) { content(if (chosen) Dark else Light) }
}

@Composable
internal fun Line(
    text: String, colour: Color, size: TextUnit, weight: FontWeight = FontWeight.Normal, modifier: Modifier = Modifier,
) = Text(text, modifier, color = colour, fontSize = size, fontWeight = weight, maxLines = 1, overflow = TextOverflow.Ellipsis)

@Composable
internal fun Bar(value: Double, modifier: Modifier = Modifier, colour: Color = Light, height: Dp = 3.dp) {
    Box(modifier.height(height).clip(CircleShape).background(Color(0x73808A9B))) {
        Box(Modifier.fillMaxHeight().fillMaxWidth(value.toFloat().coerceIn(0f, 1f)).background(colour))
    }
}

/** Reads the programmes of these channels, and again now and then while new ones come in. */
@Composable
internal fun LoadEvents(tv: TvState, ui: TvUi, channels: List<Int>) {
    LaunchedEffect(channels) {
        channels.filter { it !in ui.events }.forEach {
            ui.events[it] = withContext(Dispatchers.IO) { Core.guideEvents(it) }
        }
        var version = tv.guideVersion
        while (true) {
            delay(4000)
            if (version == tv.guideVersion)
                continue
            version = tv.guideVersion
            channels.forEach {
                ui.events[it] = withContext(Dispatchers.IO) { Core.guideEvents(it) }
            }
        }
    }
}
