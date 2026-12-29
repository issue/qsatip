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
        TopAppBar(title = { Text("Settings") })
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                SectionHeader("Servers", Modifier.weight(1f))
                IconButton({ adding = true }, Modifier.padding(top = 8.dp, end = 4.dp)) {
                    Icon(Icons.Filled.Add, "Add a server", tint = MaterialTheme.colorScheme.primary)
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
            Footnote("Servers on the network are found by themselves. Others can be added with +.")
            if (tv.currentServer != null)
                ListItem(
                    onClick = { tv.openSearch() },
                    supportingContent = { Text("Finds what the server's antenna or cable receives.") },
                ) { Text("Search for channels") }
            if (tv.channelOrder != 0)
                Choice("Channel order when reloading", listOf("My order", "Server's order"), tv.channelOrder - 1) {
                    tv.changeChannelOrder(it + 1)
                }
            if (tv.currentServer != null && "dvbs" in tv.scan.systems)
                ListItem(
                    onClick = { tv.openFinder() },
                    supportingContent = { Text("Helps to point a satellite dish.") },
                ) { Text("Signal finder") }
            if (tv.manualServers.isNotEmpty()) {
                SectionHeader("Added by hand")
                tv.manualServers.forEach { address ->
                    ListItem(
                        trailingContent = {
                            IconButton({ Core.removeManualServer(address) }) { Icon(Icons.Filled.Delete, "Remove") }
                        },
                    ) { Text(address) }
                }
            }

            SectionHeader("Recording")
            Stepper("Start ${tv.padBefore} min early", tv.padBefore, 0..30) { tv.setPadding(it, tv.padAfter) }
            Stepper("End ${tv.padAfter} min late", tv.padAfter, 0..60) { tv.setPadding(tv.padBefore, it) }
            Footnote("For programmes planned in the Guide, as broadcasts rarely keep to the minute.")
            LaunchedEffect(Unit) { tv.readStorages() }
            if (tv.storages.size > 1)
                Choice(
                    "Save recordings on",
                    tv.storages.map { it.name.ifEmpty { "This device" } },
                    tv.storages.indexOfFirst { it.folder == tv.recordingFolder }.coerceAtLeast(0),
                ) { tv.changeStorage(tv.storages[it]) }

            SectionHeader("Logos")
            ListItem(
                trailingContent = { Switch(tv.logos.enabled, { Core.setLogosEnabled(it) }) },
            ) { Text("Channel logos") }
            if (tv.logos.enabled) {
                val status = tv.logos.status.ifEmpty { if (tv.logos.ready) "${tv.logos.count} logos in the list" else "" }
                ListItem(
                    trailingContent = { TextButton({ Core.reloadLogos() }) { Text("Reload") } },
                ) { Text(status, style = MaterialTheme.typography.bodyMedium) }
                if (tv.logos.ready) {
                    val countries = remember(tv.logos.ready) { Core.logoCountries() }
                    val automatic = tv.logos.automaticCountryName.let { if (it.isEmpty()) "Automatic" else "Automatic ($it)" }
                    val names = listOf(automatic) + countries.map { it.name }
                    val selected = countries.indexOfFirst { it.code == tv.logos.country } + 1
                    Choice("Logos of", names, selected) { Core.setLogoCountry(if (it == 0) "" else countries[it - 1].code) }
                }
            }
            Footnote("Logos come from the tv-logos collection on GitHub, free for personal use, and are saved " +
                "on this device. They are trademarks of their channels.")

            SectionHeader("Advanced")
            Choice(
                "Receive via",
                listOf("RTP over UDP", "RTP over TCP", "HTTP"),
                tv.transport,
            ) { tv.changeTransport(it) }
            Footnote("TCP and HTTP get through networks that drop UDP, but react later to a weak signal. " +
                "Applies from the next channel.")
            val minutes = listOf(0, 15, 30, 60)
            Choice(
                "Timeshift",
                minutes.map { if (it == 0) "Off" else "$it min" },
                minutes.indexOf(tv.timeshiftMinutes).coerceAtLeast(0),
            ) { tv.changeTimeshift(minutes[it]) }
            Footnote("Keeps the last minutes of live TV on the phone, so you can pause and go back. Takes up to " +
                "about 120 MB a minute, never more than a quarter of the free space. Applies from the next channel.")

            SectionHeader("Help")
            ListItem(
                onClick = { open("log") },
                supportingContent = { Text("What the app did, to send along when something goes wrong.") },
            ) { Text("Log") }
            var detailed by remember { mutableStateOf(Core.detailedLog()) }
            ListItem(
                supportingContent = { Text("Turn it on only when asked for it.") },
                trailingContent = { Switch(detailed, { detailed = it; Core.setDetailedLog(it) }) },
            ) { Text("Detailed log") }

            SectionHeader("About")
            val version = remember {
                context.packageManager.getPackageInfo(context.packageName, 0).versionName ?: ""
            }
            ListItem(trailingContent = { Text(version) }) { Text("Version") }
            ListItem(
                onClick = { open("licenses") },
                supportingContent = { Text("GPL-3.0-or-later, and the parts from elsewhere") },
            ) { Text("Licenses") }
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
        title = { Text("Add a server") },
        text = {
            Column {
                Text("For a server that isn't found on the network by itself.", style = MaterialTheme.typography.bodyMedium)
                Spacer(Modifier.height(12.dp))
                OutlinedTextField(
                    address, { address = it },
                    label = { Text("IP address or URL of desc.xml") },
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, imeAction = ImeAction.Done),
                    keyboardActions = KeyboardActions(onDone = { add() }),
                )
            }
        },
        confirmButton = { TextButton(add, enabled = address.isNotBlank()) { Text("Add") } },
        dismissButton = { TextButton(onDismiss) { Text("Cancel") } },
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
                IconButton({ onChange(value - 1) }, enabled = value > range.first) { Icon(Icons.Filled.Remove, "Less") }
                IconButton({ onChange(value + 1) }, enabled = value < range.last) { Icon(Icons.Filled.Add, "More") }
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
            title = { Text("Log") },
            navigationIcon = { IconButton(back) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Back") } },
            actions = {
                IconButton({ Core.clearLog(); text = Core.logText() }) { Icon(Icons.Filled.Delete, "Clear") }
                IconButton({
                    val send = Intent(Intent.ACTION_SEND).setType("text/plain")
                        .putExtra(Intent.EXTRA_SUBJECT, "QSatIP log").putExtra(Intent.EXTRA_TEXT, text)
                    context.startActivity(Intent.createChooser(send, null))
                }, enabled = text.isNotEmpty()) { Icon(Icons.Filled.Share, "Share") }
            },
        )
        HorizontalDivider()
        SelectionContainer(Modifier.fillMaxSize().verticalScroll(scroll).horizontalScroll(rememberScrollState())) {
            Text(
                text.ifEmpty { "Nothing logged yet." },
                Modifier.padding(16.dp),
                style = MaterialTheme.typography.bodySmall,
                fontFamily = FontFamily.Monospace,
            )
        }
    }
}
