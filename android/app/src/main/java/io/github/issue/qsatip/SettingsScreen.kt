// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.content.Intent
import android.net.Uri
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Delete
import androidx.compose.material.icons.filled.Remove
import androidx.compose.material.icons.filled.Share
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.ListItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp

@Composable
fun SettingsScreen(tv: TvState) {
    // A page over the settings: "log" or "licenses".
    var page by remember { mutableStateOf<String?>(null) }
    BackHandler(enabled = page != null) { page = null }
    when (page) {
        "log" -> LogPage { page = null }
        "licenses" -> LicensesPage { page = null }
        else -> SettingsHome(tv, open = { page = it })
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun SettingsHome(tv: TvState, open: (String) -> Unit) {
    val context = LocalContext.current
    var adding by remember { mutableStateOf(false) }
    Column(Modifier.fillMaxSize()) {
        TopAppBar(title = { Text(tr(R.string.settings)) })
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                SectionHeader(tr(R.string.servers), Modifier.weight(1f))
                IconButton({ adding = true }, Modifier.padding(top = 8.dp, end = 4.dp)) {
                    Icon(Icons.Filled.Add, tr(R.string.add_a_server), tint = MaterialTheme.colorScheme.primary)
                }
            }
            tv.servers.forEachIndexed { row, server ->
                ListItem(
                    onClick = { Core.selectServer(row) },
                    supportingContent = { Text(if (server.tuners.isEmpty()) server.host else "${server.host} · ${server.tuners}") },
                    trailingContent = {
                        if (row == tv.status.currentServer) Icon(Icons.Filled.Check, null, tint = MaterialTheme.colorScheme.primary)
                    },
                ) { Text(server.name) }
            }
            Footnote(tr(R.string.servers_on_the_network_are_found))
            if (tv.currentServer != null)
                ListItem(
                    onClick = { tv.openSearch() },
                    supportingContent = { Text(tr(R.string.finds_what_the_servers_antenna_or)) },
                ) { Text(tr(R.string.search_for_channels)) }
            if (tv.channelOrder != 0)
                Choice(tr(R.string.channel_order_when_reloading), listOf(tr(R.string.my_order), tr(R.string.servers_order)), tv.channelOrder - 1) {
                    tv.changeChannelOrder(it + 1)
                }
            if (tv.currentServer != null && "dvbs" in tv.scan.systems)
                ListItem(
                    onClick = { tv.openFinder() },
                    supportingContent = { Text(tr(R.string.helps_to_point_a_satellite_dish)) },
                ) { Text(tr(R.string.signal_finder)) }
            if (tv.manualServers.isNotEmpty()) {
                SectionHeader(tr(R.string.added_by_hand))
                tv.manualServers.forEach { address ->
                    ListItem(
                        trailingContent = {
                            IconButton({ Core.removeManualServer(address) }) { Icon(Icons.Filled.Delete, tr(R.string.remove)) }
                        },
                    ) { Text(address) }
                }
            }

            SectionHeader(tr(R.string.recording))
            Stepper(tr(R.string.start_x_min_early, tv.padBefore), tv.padBefore, 0..30) { tv.setPadding(it, tv.padAfter) }
            Stepper(tr(R.string.end_x_min_late, tv.padAfter), tv.padAfter, 0..60) { tv.setPadding(tv.padBefore, it) }
            Footnote(tr(R.string.for_programmes_planned_in_the_guide))
            LaunchedEffect(Unit) { tv.readStorages() }
            if (tv.storages.size > 1)
                Choice(
                    tr(R.string.save_recordings_on),
                    tv.storages.map { it.name.ifEmpty { tr(R.string.this_device) } },
                    tv.storages.indexOfFirst { it.folder == tv.recordingFolder }.coerceAtLeast(0),
                ) { tv.changeStorage(tv.storages[it]) }

            SectionHeader(tr(R.string.logos))
            ListItem(
                trailingContent = { Switch(tv.logos.enabled, { Core.setLogosEnabled(it) }) },
            ) { Text(tr(R.string.channel_logos)) }
            if (tv.logos.enabled) {
                val status = tv.logos.status.ifEmpty { if (tv.logos.ready) tr(R.string.x_logos_in_the_list, tv.logos.count) else "" }
                ListItem(
                    trailingContent = { TextButton({ Core.reloadLogos() }) { Text(tr(R.string.reload)) } },
                ) { Text(status, style = MaterialTheme.typography.bodyMedium) }
                if (tv.logos.ready) {
                    val countries = remember(tv.logos.ready) { Core.logoCountries() }
                    val automatic = tv.logos.automaticCountryName.let { if (it.isEmpty()) tr(R.string.automatic) else tr(R.string.automatic_x, it) }
                    val names = listOf(automatic) + countries.map { it.name }
                    val selected = countries.indexOfFirst { it.code == tv.logos.country } + 1
                    Choice(tr(R.string.logos_of), names, selected) { Core.setLogoCountry(if (it == 0) "" else countries[it - 1].code) }
                }
            }
            Footnote(tr(R.string.logos_come_from_the_tv_logos))

            SectionHeader(tr(R.string.advanced))
            Choice(
                tr(R.string.receive_via),
                listOf(tr(R.string.rtp_over_udp), tr(R.string.rtp_over_tcp), "HTTP"),
                tv.transport,
            ) { tv.changeTransport(it) }
            Footnote(tr(R.string.tcp_and_http_get_through_networks))
            val minutes = listOf(0, 15, 30, 60)
            Choice(
                tr(R.string.timeshift),
                minutes.map { if (it == 0) tr(R.string.off) else "$it min" },
                minutes.indexOf(tv.timeshiftMinutes).coerceAtLeast(0),
            ) { tv.changeTimeshift(minutes[it]) }
            Footnote(tr(R.string.keeps_the_last_minutes_of_live))

            SectionHeader(tr(R.string.help))
            ListItem(
                onClick = { open("log") },
                supportingContent = { Text(tr(R.string.what_the_app_did_to_send)) },
            ) { Text(tr(R.string.log)) }
            var detailed by remember { mutableStateOf(Core.detailedLog()) }
            ListItem(
                supportingContent = { Text(tr(R.string.turn_it_on_only_when_asked)) },
                trailingContent = { Switch(detailed, { detailed = it; Core.setDetailedLog(it) }) },
            ) { Text(tr(R.string.detailed_log)) }

            SectionHeader(tr(R.string.about))
            val version = remember {
                context.packageManager.getPackageInfo(context.packageName, 0).versionName ?: ""
            }
            ListItem(trailingContent = { Text(version) }) { Text(tr(R.string.version)) }
            ListItem(
                onClick = { open("licenses") },
                supportingContent = { Text(tr(R.string.gpl_3_0_or_later_and)) },
            ) { Text(tr(R.string.licenses)) }
            ListItem(
                onClick = {
                    context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("https://github.com/issue/qsatip")))
                },
            ) { Text("github.com/issue/qsatip") }
            Footnote("© 2026 Baris Altuncay", Modifier.padding(bottom = 24.dp))
        }
    }
    if (adding)
        AddServer { adding = false }
}

/** Asks for a server's address. */
@Composable
fun AddServer(onDismiss: () -> Unit) {
    var address by remember { mutableStateOf("") }
    val add = {
        val text = address.trim()
        if (text.isNotEmpty())
            Core.addServer(text)
        onDismiss()
    }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(tr(R.string.add_a_server)) },
        text = {
            Column {
                Text(tr(R.string.for_a_server_that_isnt_found), style = MaterialTheme.typography.bodyMedium)
                Spacer(Modifier.height(12.dp))
                OutlinedTextField(
                    address, { address = it },
                    label = { Text(tr(R.string.ip_address_or_url_of_desc)) },
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, imeAction = ImeAction.Done),
                    keyboardActions = KeyboardActions(onDone = { add() }),
                )
            }
        },
        confirmButton = { TextButton(add, enabled = address.isNotBlank()) { Text(tr(R.string.add)) } },
        dismissButton = { TextButton(onDismiss) { Text(tr(R.string.cancel)) } },
    )
}

/** A setting with a few values, chosen from a menu. */
@Composable
private fun Choice(label: String, values: List<String>, selected: Int, onSelect: (Int) -> Unit) {
    var open by remember { mutableStateOf(false) }
    Box {
        ListItem(
            onClick = { open = true },
            trailingContent = { Text(values.getOrElse(selected) { "" }, color = MaterialTheme.colorScheme.primary) },
        ) { Text(label) }
        DropdownMenu(open, { open = false }, Modifier.padding(horizontal = 8.dp)) {
            values.forEachIndexed { i, value ->
                DropdownMenuItem(
                    text = { Text(value) },
                    trailingIcon = { if (i == selected) Icon(Icons.Filled.Check, null) },
                    onClick = { onSelect(i); open = false },
                )
            }
        }
    }
}

@Composable
private fun Stepper(label: String, value: Int, range: IntRange, onChange: (Int) -> Unit) {
    ListItem(
        trailingContent = {
            Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                IconButton({ onChange(value - 1) }, enabled = value > range.first) { Icon(Icons.Filled.Remove, tr(R.string.less)) }
                IconButton({ onChange(value + 1) }, enabled = value < range.last) { Icon(Icons.Filled.Add, tr(R.string.more)) }
            }
        },
    ) { Text(label) }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun LogPage(back: () -> Unit) {
    val context = LocalContext.current
    var text by remember { mutableStateOf(Core.logText()) }
    val scroll = rememberScrollState()
    androidx.compose.runtime.LaunchedEffect(text) { scroll.scrollTo(scroll.maxValue) }
    Column(Modifier.fillMaxSize()) {
        TopAppBar(
            title = { Text(tr(R.string.log)) },
            navigationIcon = { IconButton(back) { Icon(Icons.AutoMirrored.Filled.ArrowBack, tr(R.string.back)) } },
            actions = {
                IconButton({ Core.clearLog(); text = Core.logText() }) { Icon(Icons.Filled.Delete, tr(R.string.clear)) }
                IconButton({
                    val send = Intent(Intent.ACTION_SEND).setType("text/plain")
                        .putExtra(Intent.EXTRA_SUBJECT, tr(R.string.qsatip_log)).putExtra(Intent.EXTRA_TEXT, text)
                    context.startActivity(Intent.createChooser(send, null))
                }, enabled = text.isNotEmpty()) { Icon(Icons.Filled.Share, tr(R.string.share_2)) }
            },
        )
        HorizontalDivider()
        SelectionContainer(Modifier.fillMaxSize().verticalScroll(scroll).horizontalScroll(rememberScrollState())) {
            Text(
                text.ifEmpty { tr(R.string.nothing_logged_yet) },
                Modifier.padding(16.dp),
                style = MaterialTheme.typography.bodySmall,
                fontFamily = FontFamily.Monospace,
            )
        }
    }
}
