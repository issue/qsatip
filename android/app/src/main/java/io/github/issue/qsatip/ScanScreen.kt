// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import androidx.activity.compose.BackHandler
import androidx.activity.compose.LocalActivity
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.ListItem
import androidx.compose.material3.ListItemDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp

/** The channel search on the current server. */
@Composable
fun ScanScreen(tv: TvState) {
    var antenna by rememberSaveable { mutableStateOf(false) }
    Surface(Modifier.fillMaxSize()) {
        when {
            tv.scan.hasResult || tv.scan.running && !tv.scan.detecting -> ScanProgress(tv)
            antenna || tv.scan.detecting -> AntennaPage(tv, tv.scanForm) { antenna = false }
            else -> ScanSettings(tv, tv.scanForm) { antenna = true }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun ScanSettings(tv: TvState, form: ScanForm, openAntenna: () -> Unit) {
    val options = form.options
    // Again after the antenna page.
    LaunchedEffect(tv.scan) { form.offer(tv.scan.systems); form.readAntenna() }
    BackHandler { tv.closeSearch() }
    Column(Modifier.fillMaxSize().imePadding()) {
        TopAppBar(
            title = { Text("Search for channels") },
            navigationIcon = { IconButton({ tv.closeSearch() }) { Icon(Icons.Filled.Close, "Close") } },
            actions = { TextButton({ options?.let { tv.startSearch(it) } }, enabled = options != null) { Text("Start") } },
        )
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).navigationBarsPadding()) {
            if (form.systems.isNotEmpty())
                Pick("Reception", form.systems.map { ScanForm.systemName(it) }, form.systems.indexOf(form.system)) {
                    form.chooseSystem(form.systems[it])
                }
            when (form.system) {
                "dvbt", "dvbc" -> {
                    val cable = form.system == "dvbc"
                    val any = if (cable) "Other: enter a frequency" else "Any: search all channels"
                    Pick("Country", listOf(any) + form.countries.map { it.name },
                        form.countries.indexOfFirst { it.value == form.country } + 1) {
                        form.chooseCountry(if (it == 0) "" else form.countries[it - 1].value)
                    }
                    if (form.country.isNotEmpty()) {
                        Pick(if (cable) "Provider" else "Region", form.regions.map { it.name },
                            form.regions.indexOfFirst { it.value == form.region }) { form.region = form.regions[it].value }
                    } else if (cable) {
                        NumberField("Frequency, such as 346", "MHz", form.frequency) { form.frequency = it }
                        NumberField("Symbol rate", "kSym/s", form.symbolRate) { form.symbolRate = it }
                        Pick("Modulation", ScanForm.modulations.map { it.uppercase() }, form.modulation) { form.modulation = it }
                    } else {
                        ListItem(trailingContent = { Switch(form.vhf, { form.vhf = it }) }) { Text("Include VHF (band III)") }
                    }
                }
                "dvbs" -> {
                    Pick("Input", form.antenna.indices.map { "${it + 1}: ${form.satellite(it) ?: "not set"}" }, form.input) {
                        form.input = it
                    }
                    ListItem(
                        onClick = openAntenna,
                        supportingContent = { Text("Which satellite each input receives") },
                    ) { Text("Antenna") }
                    ListItem(trailingContent = { Switch(form.ownTransponder, { form.ownTransponder = it }) }) {
                        Text("From a transponder I enter")
                    }
                    if (form.ownTransponder) {
                        NumberField("Frequency, such as 11494", "MHz", form.frequency) { form.frequency = it }
                        Pick("Polarisation", listOf("Horizontal", "Vertical"), if (form.vertical) 1 else 0) { form.vertical = it == 1 }
                        NumberField("Symbol rate", "kSym/s", form.symbolRate) { form.symbolRate = it }
                    }
                }
            }
            Footnote(form.explanation, Modifier.padding(top = 8.dp))
            if (tv.scan.status.isNotEmpty())
                Text(tv.scan.status, Modifier.padding(16.dp), style = MaterialTheme.typography.bodyMedium)
            Footnote("TV stops during the search." + if (tv.channels.isEmpty()) "" else " Saving keeps your order, names " +
                "and favourites for channels already in the list. New channels go to the end.",
                Modifier.padding(vertical = 12.dp))
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun ScanProgress(tv: TvState) {
    val scan = tv.scan
    val activity = LocalActivity.current
    var discarding by remember { mutableStateOf(false) }
    BackHandler {
        // The search goes on without the app on the screen.
        if (scan.running) activity?.moveTaskToBack(true) else discarding = true
    }
    Column(Modifier.fillMaxSize()) {
        TopAppBar(
            title = { Text(if (scan.running) "Searching" else "Channels found") },
            actions = {
                if (scan.running) {
                    TextButton({ Core.cancelScan() }) { Text("Stop") }
                } else {
                    TextButton({ discarding = true }) { Text("Discard") }
                    TextButton({ Core.saveScan(); tv.closeSearch() }, enabled = scan.tvCount + scan.radioCount > 0) {
                        Text("Save ${scan.tvCount + scan.radioCount}")
                    }
                }
            },
        )
        Column(Modifier.fillMaxWidth().padding(16.dp)) {
            Text(
                "${scan.tvCount} TV, ${scan.radioCount} radio on ${scan.transponderCount} transponders",
                style = MaterialTheme.typography.titleMedium,
            )
            Spacer(Modifier.height(12.dp))
            Progress(scan.progress)
            Text(scan.status, Modifier.padding(top = 8.dp), style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant)
            if (scan.running) {
                val reported = scan.signalLevel > 0 || scan.signalQuality > 0
                Spacer(Modifier.height(12.dp))
                SignalBar("Signal", scan.signalLevel, scan.locked, reported)
                SignalBar("Quality", scan.signalQuality, scan.locked, reported)
            }
            if (scan.running)
                Text("You can use other apps meanwhile.", Modifier.padding(top = 8.dp),
                    style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        HorizontalDivider()
        LazyColumn(Modifier.fillMaxSize().navigationBarsPadding()) {
            items(scan.found) { Text(it, Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp)) }
        }
    }
    if (discarding)
        Confirm(
            "Discard the channels found?", "The channel list stays as it is.", "Discard",
            { Core.discardScan(); tv.closeSearch() }, { discarding = false },
        )
}

/** Green once the tuner has locked. */
@Composable
private fun SignalBar(name: String, percent: Int, locked: Boolean, reported: Boolean) {
    Row(Modifier.fillMaxWidth().padding(vertical = 3.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(name, Modifier.width(64.dp), style = MaterialTheme.typography.bodyMedium)
        LinearProgressIndicator(
            progress = { percent / 100f }, Modifier.weight(1f),
            color = if (locked) SignalGood else SignalWeak, drawStopIndicator = {},
        )
        Text(if (reported) "$percent %" else "–", Modifier.width(56.dp), textAlign = TextAlign.End,
            style = MaterialTheme.typography.bodyMedium)
    }
}

/**
 * Which satellite each input (src) of the server receives. What an input means (DiSEqC, Unicable, a rotor
 * position) is set up on the server.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun AntennaPage(tv: TvState, form: ScanForm, back: () -> Unit) {
    val busy = tv.scan.running
    val positions = form.positions
    // Detecting changes it too.
    LaunchedEffect(tv.scan) { form.readAntenna() }
    BackHandler { if (!busy) back() }
    Column(Modifier.fillMaxSize()) {
        TopAppBar(
            title = { Text("Antenna") },
            navigationIcon = {
                IconButton(back, enabled = !busy) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Back") }
            },
        )
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).navigationBarsPadding()) {
            form.antenna.forEachIndexed { i, a ->
                Pick("Input ${i + 1}", listOf("Not used") + positions.map { it.name },
                    if (a.used) positions.indexOfFirst { it.orbital == a.orbital } + 1 else 0,
                    enabled = !busy, details = listOf("") + positions.map { it.satellites },
                    shown = form.satellite(i) ?: "Not used") { form.setSatellite(i, positions.getOrNull(it - 1)) }
            }
            Footnote("What each input means is set up on the server: DiSEqC, Unicable, a rotor position. Usually inputs " +
                "1 to 4 are DiSEqC A to D, and with a single LNB only input 1 is used.")
            Row(Modifier.padding(horizontal = 4.dp)) {
                TextButton({ form.setInputs(form.antenna.size + 1) }, enabled = !busy && form.antenna.size < 255) { Text("Add input") }
                TextButton({ form.setInputs(form.antenna.size - 1) }, enabled = !busy && form.antenna.size > 1) { Text("Remove last input") }
            }
            HorizontalDivider(Modifier.padding(vertical = 8.dp))
            if (tv.scan.detecting) {
                Column(Modifier.padding(16.dp)) {
                    Progress(tv.scan.progress)
                    Text(tv.scan.status, Modifier.padding(top = 8.dp), style = MaterialTheme.typography.bodyMedium)
                }
                TextButton({ Core.cancelScan() }, Modifier.padding(horizontal = 4.dp)) { Text("Stop") }
            } else {
                TextButton({ tv.detectSatellites() }, Modifier.padding(horizontal = 4.dp), enabled = !busy) { Text("Detect satellites") }
                if (tv.scan.status.isNotEmpty())
                    Text(tv.scan.status, Modifier.padding(horizontal = 16.dp), style = MaterialTheme.typography.bodyMedium)
                Footnote("Tries each input and sets the satellite it receives.")
                TextButton({ tv.openFinder() }, Modifier.padding(horizontal = 4.dp), enabled = !busy) { Text("Signal finder") }
                Footnote("Helps to point the dish.")
            }
        }
    }
}

@Composable
private fun NumberField(label: String, unit: String, value: String, onChange: (String) -> Unit) {
    OutlinedTextField(
        value, onChange,
        Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 6.dp),
        label = { Text(label) },
        suffix = { Text(unit) },
        singleLine = true,
        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal),
    )
}

/** A setting chosen from a list, which can be long. */
@Composable
fun Pick(
    label: String,
    values: List<String>,
    selected: Int,
    enabled: Boolean = true,
    details: List<String> = emptyList(),
    shown: String = values.getOrElse(selected) { "" },
    onSelect: (Int) -> Unit,
) {
    var open by remember { mutableStateOf(false) }
    ListItem(
        onClick = { open = true },
        enabled = enabled,
        supportingContent = { Text(shown, color = MaterialTheme.colorScheme.primary) },
    ) { Text(label) }
    if (!open)
        return
    AlertDialog(
        onDismissRequest = { open = false },
        title = { Text(label) },
        text = {
            LazyColumn(state = rememberLazyListState((selected - 2).coerceAtLeast(0))) {
                itemsIndexed(values) { i, value ->
                    ListItem(
                        onClick = { open = false; onSelect(i) },
                        supportingContent = details.getOrNull(i)?.takeIf { it.isNotEmpty() }?.let { { Text(it) } },
                        trailingContent = { if (i == selected) Icon(Icons.Filled.Check, null) },
                        colors = ListItemDefaults.colors(containerColor = Color.Transparent),
                    ) { Text(value) }
                }
            }
        },
        confirmButton = { TextButton({ open = false }) { Text("Cancel") } },
    )
}
