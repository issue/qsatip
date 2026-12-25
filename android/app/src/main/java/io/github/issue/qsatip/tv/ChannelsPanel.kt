// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip.tv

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
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Lock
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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.issue.qsatip.Channel
import io.github.issue.qsatip.ChannelBadge
import io.github.issue.qsatip.EmptyState
import io.github.issue.qsatip.TvState
import kotlinx.coroutines.delay
import java.util.Date

/** The channel list, over the picture that plays on. */
@Composable
internal fun ChannelsPanel(tv: TvState, ui: TvUi) {
    if (tv.servers.isEmpty() || (tv.channels.isEmpty() && tv.channelView == 0)) {
        Box(Modifier.fillMaxSize().background(Dark).padding(start = Left, end = Edge), contentAlignment = Alignment.Center) {
            when {
                tv.servers.isEmpty() -> EmptyState("No servers found",
                    "Searching the network. You can also add a server by address: press left, then open Settings.")
                tv.status.loadingChannels -> CircularProgressIndicator(color = Light)
                else -> EmptyState("No channels", "This server has no channel list of its own.")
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
                Line(tv.channelViews.getOrElse(tv.channelView) { "Channels" }, Light, 21.sp, FontWeight.Medium,
                    Modifier.weight(1f))
                tv.channelViews.getOrNull(ui.nextView)?.let { Line("$it ▸", Hint, 14.sp) }
            }
            Spacer(Modifier.height(12.dp))
            if (tv.channels.isEmpty())
                Text("No channels in this list. To add one, hold OK on it in another list.",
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
            Line("Next, ${clock(next.startMs)}: ${next.title}", Soft, 14.sp)
        else if (channel.nextTitle.isNotEmpty())
            Line("Next: ${channel.nextTitle}", Soft, 14.sp)
    }
}

@Composable
internal fun clock(ms: Double): String {
    val context = LocalContext.current
    return remember(ms) { android.text.format.DateFormat.getTimeFormat(context).format(Date(ms.toLong())) }
}
