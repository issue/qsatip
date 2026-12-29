// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Dns
import androidx.compose.material.icons.filled.FilterList
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.SortByAlpha
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TextField
import androidx.compose.material3.TextFieldDefaults
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.pulltorefresh.PullToRefreshBox
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun ChannelsScreen(tv: TvState) {
    var searching by remember { mutableStateOf(false) }
    var search by remember { mutableStateOf("") }
    var viewMenu by remember { mutableStateOf(false) }
    var serverMenu by remember { mutableStateOf(false) }
    var sortMenu by remember { mutableStateOf(false) }
    var addingList by remember { mutableStateOf(false) }
    var renamingList by remember { mutableStateOf(false) }
    var deletingList by remember { mutableStateOf(false) }
    val shownList = tv.shownList

    LaunchedEffect(search) { Core.setChannelFilter(search) }

    Column(Modifier.fillMaxSize()) {
        TopAppBar(
            title = {
                if (searching) {
                    TextField(
                        search, { search = it },
                        placeholder = { Text("Search channels") },
                        singleLine = true,
                        colors = TextFieldDefaults.colors(
                            focusedContainerColor = Color.Transparent,
                            unfocusedContainerColor = Color.Transparent,
                        ),
                        modifier = Modifier.fillMaxWidth(),
                    )
                } else {
                    Text(title(tv), maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
            },
            navigationIcon = {
                Box {
                    IconButton({ viewMenu = true }) { Icon(Icons.Filled.FilterList, "View") }
                    DropdownMenu(viewMenu, { viewMenu = false }) {
                        tv.channelViews.forEachIndexed { view, name ->
                            DropdownMenuItem(
                                text = { Text(name) },
                                onClick = { Core.setChannelView(view); viewMenu = false },
                                trailingIcon = { if (view == tv.channelView) Icon(Icons.Filled.Check, null) },
                            )
                        }
                        HorizontalDivider()
                        DropdownMenuItem(
                            text = { Text("New favourites list…") },
                            leadingIcon = { Icon(Icons.Filled.Add, null) },
                            onClick = { viewMenu = false; addingList = true },
                        )
                        if (shownList != null) {
                            DropdownMenuItem(text = { Text("Rename list…") }, onClick = { viewMenu = false; renamingList = true })
                            DropdownMenuItem(text = { Text("Delete list…") }, onClick = { viewMenu = false; deletingList = true })
                        }
                    }
                }
            },
            actions = {
                if (searching) {
                    IconButton({ searching = false; search = "" }) { Icon(Icons.Filled.Close, "Close search") }
                } else {
                    IconButton({ searching = true }) { Icon(Icons.Filled.Search, "Search") }
                }
                if (shownList == null && tv.channels.isNotEmpty()) {
                    Box {
                        IconButton({ sortMenu = true }) { Icon(Icons.Filled.SortByAlpha, "Sort") }
                        DropdownMenu(sortMenu, { sortMenu = false }) {
                            DropdownMenuItem(text = { Text("Sort by name") }, onClick = { Core.sortChannelsByName(); sortMenu = false })
                            DropdownMenuItem(text = { Text("Sort by number") }, onClick = { Core.sortChannelsByNumber(); sortMenu = false })
                        }
                    }
                }
                if (tv.servers.size > 1) {
                    Box {
                        IconButton({ serverMenu = true }) { Icon(Icons.Filled.Dns, "Server") }
                        DropdownMenu(serverMenu, { serverMenu = false }) {
                            tv.servers.forEachIndexed { row, server ->
                                DropdownMenuItem(
                                    text = { Text(server.name) },
                                    onClick = { Core.selectServer(row); serverMenu = false },
                                    trailingIcon = { if (row == tv.status.currentServer) Icon(Icons.Filled.Check, null) },
                                )
                            }
                        }
                    }
                }
            },
        )
        when {
            tv.servers.isEmpty() -> EmptyState(
                "No servers found",
                "Searching the network. You can also add a server by address in Settings.",
            )
            tv.channels.isEmpty() && search.isEmpty() && tv.channelView == 0 ->
                if (tv.status.loadingChannels) {
                    Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) { CircularProgressIndicator() }
                } else {
                    EmptyState(
                        "No channels",
                        "This server has no channel list of its own. Search for the channels it receives.",
                    ) { Button({ tv.openSearch() }) { Text("Search for channels") } }
                }
            tv.channels.isEmpty() && search.isEmpty() && shownList != null -> EmptyState(
                "No channels in this list",
                "Add channels by touching and holding them in the channel list.",
            )
            else -> ChannelList(tv)
        }
    }

    if (addingList)
        TextPrompt("New favourites list", "", "Add", { Core.addFavouriteList(it) }, { addingList = false })
    if (renamingList && shownList != null)
        TextPrompt("Rename list", tv.favouriteLists[shownList], "Rename",
            { Core.renameFavouriteList(shownList, it) }, { renamingList = false })
    if (deletingList && shownList != null)
        Confirm(
            "Delete the list “${tv.favouriteLists[shownList]}”?",
            "The channels stay in the channel list.",
            "Delete list",
            { Core.setChannelView(0); Core.removeFavouriteList(shownList) },
            { deletingList = false },
        )
}

private fun title(tv: TvState) =
    if (tv.channelView > 0 && tv.channelView < tv.channelViews.size) tv.channelViews[tv.channelView]
    else tv.currentServer?.name ?: "Channels"

@OptIn(ExperimentalMaterial3Api::class, ExperimentalFoundationApi::class)
@Composable
private fun ChannelList(tv: TvState) {
    var menuFor by remember { mutableStateOf<Channel?>(null) }
    var renaming by remember { mutableStateOf<Channel?>(null) }
    var newListFor by remember { mutableStateOf<Channel?>(null) }
    var deleting by remember { mutableStateOf<Channel?>(null) }
    var refreshing by remember { mutableStateOf(false) }
    var askingOrder by remember { mutableStateOf(false) }
    val scope = rememberCoroutineScope()

    // Merges the server's own list into the saved one.
    fun load() {
        Core.importServerList()
        scope.launch {
            delay(300)
            repeat(100) { if (tv.status.loadingChannels) delay(100) }
            refreshing = false
        }
    }

    PullToRefreshBox(
        isRefreshing = refreshing,
        onRefresh = {
            refreshing = true
            if (Core.askForOrder()) askingOrder = true else load()
        },
    ) {
        LazyColumn(Modifier.fillMaxSize()) {
            items(tv.channels, key = { it.index }) { channel ->
                Box {
                    ChannelRow(
                        channel,
                        current = channel.index == tv.status.currentChannel,
                        modifier = Modifier.combinedClickable(
                            enabled = true,
                            onClick = { if (channel.playable) tv.play(channel) },
                            onLongClick = { menuFor = channel },
                        ),
                    )
                    DropdownMenu(menuFor == channel, { menuFor = null }) {
                        ChannelMenu(tv, channel, close = { menuFor = null },
                            rename = { renaming = it }, newList = { newListFor = it }, delete = { deleting = it })
                    }
                }
            }
        }
    }

    if (askingOrder) {
        AlertDialog(
            onDismissRequest = { askingOrder = false; refreshing = false },
            title = { Text("Load the server's channel list") },
            text = { Text("Keep your channel order, or use the order of the server's list? You can change this in the settings.") },
            confirmButton = { TextButton({ askingOrder = false; tv.changeChannelOrder(1); load() }) { Text("Keep my order") } },
            dismissButton = { TextButton({ askingOrder = false; tv.changeChannelOrder(2); load() }) { Text("Use the server's order") } },
        )
    }
    renaming?.let { channel ->
        TextPrompt(
            "Rename channel", channel.name, "Rename",
            { Core.renameChannel(channel.index, it) }, { renaming = null },
            message = if (channel.renamed) "The server calls it “${channel.originalName}”. An empty name brings that back." else "",
        )
    }
    newListFor?.let { channel ->
        TextPrompt("New favourites list", "", "Add", {
            val list = Core.addFavouriteList(it) - Core.FIRST_FAVOURITE_VIEW
            Core.setFavourite(channel.index, list, true)
        }, { newListFor = null })
    }
    deleting?.let { channel ->
        Confirm(
            "Delete “${channel.name}” from the channel list?",
            "A channel search or the server's list brings it back. To keep it out of sight, hide it instead.",
            "Delete channel",
            { Core.removeChannel(channel.index) },
            { deleting = null },
        )
    }
}

@Composable
private fun ChannelMenu(
    tv: TvState,
    channel: Channel,
    close: () -> Unit,
    rename: (Channel) -> Unit,
    newList: (Channel) -> Unit,
    delete: (Channel) -> Unit,
) {
    Text("Favourites", Modifier.padding(horizontal = 16.dp, vertical = 4.dp),
        style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.primary)
    tv.favouriteLists.forEachIndexed { list, name ->
        val on = list in channel.favouriteLists
        DropdownMenuItem(
            text = { Text(name) },
            trailingIcon = { if (on) Icon(Icons.Filled.Check, null) },
            onClick = { Core.setFavourite(channel.index, list, !on); close() },
        )
    }
    DropdownMenuItem(text = { Text("New list…") }, leadingIcon = { Icon(Icons.Filled.Add, null) },
        onClick = { close(); newList(channel) })
    HorizontalDivider()
    DropdownMenuItem(text = { Text("Rename…") }, onClick = { close(); rename(channel) })
    DropdownMenuItem(text = { Text(if (channel.hidden) "Show" else "Hide") },
        onClick = { Core.setChannelHidden(channel.index, !channel.hidden); close() })
    DropdownMenuItem(text = { Text("Delete…", color = MaterialTheme.colorScheme.error) }, onClick = { close(); delete(channel) })
}

