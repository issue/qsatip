// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.FiberManualRecord
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Search
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TextField
import androidx.compose.material3.TextFieldDefaults
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay

/** Where the guide tab is: its list, a channel's programmes, or one programme. */
private sealed interface GuidePage {
    data class ChannelPage(val channel: Channel) : GuidePage
    data class EventPage(val event: GuideEvent) : GuidePage
}

@Composable
fun GuideScreen(tv: TvState) {
    var pages by remember { mutableStateOf(listOf<GuidePage>()) }
    BackHandler(enabled = pages.isNotEmpty()) { pages = pages.dropLast(1) }
    val open = { page: GuidePage -> pages = pages + page }
    val back = { pages = pages.dropLast(1) }
    when (val page = pages.lastOrNull()) {
        null -> GuideHome(tv, open)
        is GuidePage.ChannelPage -> ChannelGuide(tv, page.channel, open, back)
        is GuidePage.EventPage -> EventDetails(tv, page.event, back)
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun GuideHome(tv: TvState, open: (GuidePage) -> Unit) {
    var searching by remember { mutableStateOf(false) }
    var search by remember { mutableStateOf("") }
    var results by remember { mutableStateOf(listOf<GuideEvent>()) }
    var confirmUpdate by remember { mutableStateOf(false) }
    val guideChannels = tv.channels.filter { it.hasGuide }

    LaunchedEffect(search, tv.guideVersion) {
        if (search.isEmpty()) {
            results = emptyList()
            return@LaunchedEffect
        }
        delay(250) // a pause in typing
        results = Core.searchGuide(search)
    }

    Column(Modifier.fillMaxSize()) {
        TopAppBar(
            title = {
                if (searching) {
                    TextField(
                        search, { search = it },
                        placeholder = { Text(tr(R.string.search_programmes)) },
                        singleLine = true,
                        colors = TextFieldDefaults.colors(
                            focusedContainerColor = Color.Transparent,
                            unfocusedContainerColor = Color.Transparent,
                        ),
                        modifier = Modifier.fillMaxWidth(),
                    )
                } else {
                    Text(tr(R.string.guide))
                }
            },
            actions = {
                if (searching) {
                    IconButton({ searching = false; search = "" }) { Icon(Icons.Filled.Close, tr(R.string.close_search)) }
                } else {
                    IconButton({ searching = true }) { Icon(Icons.Filled.Search, tr(R.string.search)) }
                }
                IconButton({ confirmUpdate = true }, enabled = !tv.guideUpdate.running && tv.channels.isNotEmpty()) {
                    Icon(Icons.Filled.Refresh, tr(R.string.update_guide))
                }
            },
        )
        when {
            search.isNotEmpty() ->
                if (results.isEmpty()) {
                    EmptyState(tr(R.string.no_results), tr(R.string.nothing_in_the_guide_matches_x, search))
                } else {
                    LazyColumn(Modifier.fillMaxSize()) {
                        items(results, key = { "${it.channelIndex}-${it.startMs}" }) { event ->
                            EventRow(event, showChannel = true, Modifier.clickable { open(GuidePage.EventPage(event)) })
                        }
                    }
                }
            guideChannels.isEmpty() && !tv.guideUpdate.running -> EmptyState(
                tr(R.string.no_programme_guide),
                tr(R.string.the_guide_comes_with_the_channels),
            ) {
                Button({ confirmUpdate = true }, enabled = tv.channels.isNotEmpty()) { Text(tr(R.string.update_guide)) }
            }
            else -> LazyColumn(Modifier.fillMaxSize()) {
                if (tv.guideUpdate.running)
                    item { UpdateProgress(tv) }
                items(guideChannels, key = { it.index }) { channel ->
                    ChannelRow(channel, channel.index == tv.status.currentChannel,
                        Modifier.clickable { open(GuidePage.ChannelPage(channel)) })
                }
            }
        }
    }
    if (confirmUpdate)
        Confirm(
            tr(R.string.update_the_guide_of_all_channels),
            tr(R.string.this_visits_every_transponder_and_takes),
            tr(R.string.update_guide),
            { tv.updateGuide() },
            { confirmUpdate = false },
        )
}

@Composable
private fun UpdateProgress(tv: TvState) {
    Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(tr(R.string.updating_the_guide), Modifier.weight(1f), style = MaterialTheme.typography.titleSmall)
            TextButton({ Core.cancelGuideUpdate() }) { Text(tr(R.string.cancel)) }
        }
        Progress(tv.guideUpdate.progress)
        if (tv.guideUpdate.status.isNotEmpty())
            Footnote(tv.guideUpdate.status, Modifier.padding(top = 4.dp))
        Footnote(tr(R.string.you_can_use_other_apps_meanwhile), Modifier.padding(top = 4.dp))
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun ChannelGuide(tv: TvState, channel: Channel, open: (GuidePage) -> Unit, back: () -> Unit) {
    var events by remember { mutableStateOf(listOf<GuideEvent>()) }
    LaunchedEffect(channel.index, tv.guideVersion) { events = Core.guideEvents(channel.index) }
    Column(Modifier.fillMaxSize()) {
        TopAppBar(
            title = { Text(channel.name, maxLines = 1, overflow = TextOverflow.Ellipsis) },
            navigationIcon = { IconButton(back) { Icon(Icons.AutoMirrored.Filled.ArrowBack, tr(R.string.back)) } },
            actions = {
                if (channel.playable)
                    IconButton({ tv.play(channel) }) { Icon(Icons.Filled.PlayArrow, tr(R.string.watch)) }
            },
        )
        if (events.isEmpty()) {
            EmptyState(tr(R.string.no_programmes), tr(R.string.nothing_known_for_x_yet, channel.name))
        } else {
            LazyColumn(Modifier.fillMaxSize()) {
                events.groupBy { it.day }.forEach { (day, dayEvents) ->
                    item(key = "day-$day") { SectionHeader(day) }
                    items(dayEvents, key = { "${it.channelIndex}-${it.startMs}" }) { event ->
                        EventRow(event, showChannel = false, Modifier.clickable { open(GuidePage.EventPage(event)) })
                    }
                }
            }
        }
    }
}

@Composable
fun EventRow(event: GuideEvent, showChannel: Boolean, modifier: Modifier = Modifier) {
    Row(
        modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Text(
            event.timeText.substringBefore("–"),
            TimeColumn,
            style = MaterialTheme.typography.bodyMedium,
            color = if (event.running) MaterialTheme.colorScheme.onSurface else MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Column(Modifier.weight(1f)) {
            Text(
                event.title,
                style = MaterialTheme.typography.bodyLarge,
                fontWeight = if (event.running) FontWeight.SemiBold else FontWeight.Normal,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
            )
            val detail = if (showChannel) "${event.channelName} · ${event.day}" else event.shortText
            if (detail.isNotEmpty())
                Text(detail, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 1, overflow = TextOverflow.Ellipsis)
            if (event.running) {
                Spacer(Modifier.height(4.dp))
                Progress(event.progress)
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun EventDetails(tv: TvState, event: GuideEvent, back: () -> Unit) {
    val channel = tv.channel(event.channelIndex)
    // Read again when the recordings change.
    val planned = remember(tv.recordings) { Core.isPlanned(event.channelIndex, event.startMs) }
    Column(Modifier.fillMaxSize()) {
        TopAppBar(
            title = {},
            navigationIcon = { IconButton(back) { Icon(Icons.AutoMirrored.Filled.ArrowBack, tr(R.string.back)) } },
        )
        Column(
            Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            Text(event.channelName, style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            Text(event.title, style = MaterialTheme.typography.headlineSmall, fontWeight = FontWeight.Bold)
            if (event.shortText.isNotEmpty())
                Text(event.shortText, style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
            Text(facts(event), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
            if (event.running)
                Progress(event.progress)
            if (channel != null && event.running && channel.playable)
                Button({ tv.play(channel) }, Modifier.fillMaxWidth()) {
                    Icon(Icons.Filled.PlayArrow, null)
                    Text(tr(R.string.watch), Modifier.padding(start = 8.dp))
                }
            if (event.endMs > System.currentTimeMillis()) {
                if (planned) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(Icons.Filled.FiberManualRecord, null, tint = MaterialTheme.colorScheme.error)
                        Text(if (event.running) tr(R.string.being_recorded) else tr(R.string.recording_planned),
                            Modifier.padding(start = 8.dp), color = MaterialTheme.colorScheme.error,
                            style = MaterialTheme.typography.titleSmall)
                    }
                } else {
                    OutlinedButton(
                        { Core.recordEvent(event) },
                        Modifier.fillMaxWidth(),
                        colors = ButtonDefaults.outlinedButtonColors(contentColor = MaterialTheme.colorScheme.error),
                    ) {
                        Icon(Icons.Filled.FiberManualRecord, null)
                        Text(tr(R.string.record), Modifier.padding(start = 8.dp))
                    }
                }
            }
            if (event.longText.isNotEmpty())
                SelectionContainer { Text(event.longText, style = MaterialTheme.typography.bodyLarge) }
            Spacer(Modifier.height(16.dp))
        }
    }
}

private fun facts(event: GuideEvent) = buildList {
    add("${event.day}, ${event.timeText}")
    add("${event.minutes} min")
    if (event.genre.isNotEmpty()) add(event.genre)
    if (event.age > 0) add(tr(R.string.from_x, event.age))
}.joinToString(" · ")
