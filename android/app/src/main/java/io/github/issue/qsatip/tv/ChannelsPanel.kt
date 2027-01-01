// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip.tv

import androidx.compose.foundation.background
import androidx.compose.foundation.border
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
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Lock
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.Star
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.issue.qsatip.Channel
import io.github.issue.qsatip.ChannelBadge
import io.github.issue.qsatip.Core
import io.github.issue.qsatip.EmptyState
import io.github.issue.qsatip.R
import io.github.issue.qsatip.TvState
import io.github.issue.qsatip.tr
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import java.util.Date

/** The channel list, over the picture that plays on. */
@Composable
internal fun ChannelsPanel(tv: TvState, ui: TvUi) {
    if (tv.servers.isEmpty() || (tv.channels.isEmpty() && tv.channelView == 0)) {
        Box(Modifier.fillMaxSize().background(Dark).padding(start = Left, end = Edge), contentAlignment = Alignment.Center) {
            when {
                tv.servers.isEmpty() -> EmptyState(tr(R.string.no_servers_found),
                    tr(R.string.searching_the_network_you_can_also_2))
                tv.status.loadingChannels -> CircularProgressIndicator(color = Light)
                else -> EmptyState(tr(R.string.no_channels),
                    tr(R.string.this_server_has_no_channel_list_2))
            }
        }
        return
    }
    val chosen = ui.chosenChannel()
    // Not for every row that is only passed.
    var resting by remember { mutableStateOf<Int?>(null) }
    LaunchedEffect(chosen?.index) {
        delay(250)
        resting = chosen?.index
    }
    LoadEvents(tv, ui, listOfNotNull(resting))

    Box(Modifier.fillMaxSize()) {
        Column(Modifier.fillMaxHeight().width(460.dp).background(Panel).padding(start = Left, end = 14.dp, top = 27.dp)) {
            Row(Modifier.padding(horizontal = 14.dp), verticalAlignment = Alignment.Bottom) {
                Line(tv.channelViews.getOrElse(tv.channelView) { tr(R.string.channels) }, Light, 21.sp, FontWeight.Medium,
                    Modifier.weight(1f))
                tv.channelViews.getOrNull(ui.nextView)?.let { Line("$it ▸", Hint, 14.sp) }
            }
            Spacer(Modifier.height(12.dp))
            if (tv.channels.isEmpty())
                Text(tr(R.string.no_channels_in_this_list_to),
                    Modifier.padding(horizontal = 14.dp), color = Soft, fontSize = 15.sp)
            val list = rememberLazyListState(maxOf(0, ui.channelAt - 3))
            Follow(list, ui.channelAt)
            LazyColumn(state = list, verticalArrangement = Arrangement.spacedBy(4.dp)) {
                itemsIndexed(tv.channels, key = { _, c -> c.index }) { i, channel ->
                    ChannelLine(channel, i == ui.channelAt && !ui.railOpen, channel.index == ui.channel?.index)
                }
                item { Spacer(Modifier.height(27.dp)) }
            }
        }
        if (chosen != null && chosen.nowTitle.isNotEmpty())
            Details(ui, chosen, Modifier.align(Alignment.BottomEnd).padding(start = 484.dp, end = Edge, bottom = 27.dp))
    }
}

/** Finds channels by name, in all lists. */
@Composable
internal fun SearchPanel(tv: TvState, ui: TvUi) {
    val text = ui.searchText.trim()
    LaunchedEffect(text, tv.channels) {
        if (text.isNotEmpty())
            ui.showFound(text, withContext(Dispatchers.IO) { Core.searchChannels(text) })
    }
    val chosen = ui.found.getOrNull(ui.foundAt)
    LoadEvents(tv, ui, listOfNotNull(chosen?.index))
    val field = remember { FocusRequester() }
    val keyboard = LocalSoftwareKeyboardController.current
    LaunchedEffect(ui.keyboard) {
        field.requestFocus()
        keyboard?.show()
    }

    Box(Modifier.fillMaxSize()) {
        Column(Modifier.fillMaxHeight().width(460.dp).background(Panel).padding(start = Left, end = 14.dp, top = 27.dp)) {
            val inField = ui.foundAt < 0 && !ui.railOpen
            Row(
                Modifier.fillMaxWidth().height(44.dp).background(Color(0xFF283142), CircleShape)
                    .then(if (inField) Modifier.border(2.dp, Light, CircleShape) else Modifier).padding(horizontal = 14.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Icon(Icons.Filled.Search, null, Modifier.size(20.dp), tint = Soft)
                Box(Modifier.weight(1f)) {
                    if (ui.searchText.isEmpty())
                        Line(tr(R.string.search_channels), Soft, 16.sp)
                    BasicTextField(
                        ui.searchText, ui::search, Modifier.fillMaxWidth().focusRequester(field),
                        textStyle = TextStyle(color = Light, fontSize = 16.sp),
                        cursorBrush = SolidColor(Light),
                        singleLine = true,
                        keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search),
                        keyboardActions = KeyboardActions(onSearch = { keyboard?.hide(); ui.toFound() }),
                    )
                }
            }
            Spacer(Modifier.height(12.dp))
            if (text.isNotEmpty() && ui.foundFor == text && ui.found.isEmpty())
                Text(tr(R.string.no_channel_with_x, text), Modifier.padding(horizontal = 14.dp), color = Soft, fontSize = 15.sp)
            val list = rememberLazyListState()
            Follow(list, maxOf(0, ui.foundAt))
            LazyColumn(state = list, verticalArrangement = Arrangement.spacedBy(4.dp)) {
                itemsIndexed(ui.found, key = { _, c -> c.index }) { i, channel ->
                    ChannelLine(channel, i == ui.foundAt && !ui.railOpen, channel.index == ui.channel?.index)
                }
                item { Spacer(Modifier.height(27.dp)) }
            }
        }
        if (chosen != null && chosen.nowTitle.isNotEmpty())
            Details(ui, chosen, Modifier.align(Alignment.BottomEnd).padding(start = 484.dp, end = Edge, bottom = 27.dp))
    }
}

@Composable
private fun ChannelLine(channel: Channel, chosen: Boolean, playing: Boolean) {
    FocusRow(chosen, playing, 52.dp) { colour ->
        Text(if (channel.number > 0) channel.number.toString() else "", Modifier.width(30.dp), color = colour,
            fontSize = 14.sp, textAlign = TextAlign.End, maxLines = 1)
        ChannelBadge(channel, Modifier.size(46.dp, 34.dp))
        Column(Modifier.weight(1f)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                Line(channel.name, colour, 15.sp, FontWeight.Medium, Modifier.weight(1f, fill = false))
                if (channel.favourite)
                    Icon(Icons.Filled.Star, null, Modifier.size(13.dp), tint = if (chosen) colour else Color(0xFFF2C200))
                if (channel.scrambled)
                    Icon(Icons.Filled.Lock, null, Modifier.size(13.dp), tint = colour)
            }
            if (channel.nowTitle.isNotEmpty())
                Line(channel.nowTitle, colour.copy(alpha = 0.78f), 13.sp)
        }
        if (channel.nowTitle.isNotEmpty() && channel.nowProgress >= 0)
            Bar(channel.nowProgress, Modifier.width(42.dp), Color(0xFF3D86EA))
    }
}

/** What runs on the chosen channel. */
@Composable
private fun Details(ui: TvUi, channel: Channel, modifier: Modifier) {
    val now = System.currentTimeMillis()
    val events = ui.events[channel.index].orEmpty()
    val at = events.indexOfFirst { it.at(now) }
    val event = events.getOrNull(at)
    Column(modifier.fillMaxWidth().background(Color(0xDB0C0F15), RoundedCornerShape(12.dp)).padding(20.dp, 16.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Text(channel.nowTitle, color = Light, fontSize = 21.sp, lineHeight = 25.sp, fontWeight = FontWeight.Medium,
            maxLines = 2, overflow = TextOverflow.Ellipsis)
        if (event != null) {
            Line(listOf(event.timeText, event.genre).filter { it.isNotEmpty() }.joinToString(" · "), Soft, 14.sp)
            val text = event.longText.ifEmpty { event.shortText }
            if (text.isNotEmpty())
                Text(text, color = Soft, fontSize = 14.sp, lineHeight = 19.sp, maxLines = 5, overflow = TextOverflow.Ellipsis)
        }
        val next = events.getOrNull(at + 1)?.takeIf { at >= 0 }
        if (next != null)
            Line(tr(R.string.next_x_x, clock(next.startMs), next.title), Soft, 14.sp)
        else if (channel.nextTitle.isNotEmpty())
            Line(tr(R.string.next_x, channel.nextTitle), Soft, 14.sp)
    }
}

@Composable
internal fun clock(ms: Double): String {
    val context = LocalContext.current
    return remember(ms) { android.text.format.DateFormat.getTimeFormat(context).format(Date(ms.toLong())) }
}
