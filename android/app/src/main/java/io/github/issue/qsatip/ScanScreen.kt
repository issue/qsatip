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
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp

/** The channel search on the current server. */
@Composable
fun ScanScreen(tv: TvState) {
    var antenna by rememberSaveable { mutableStateOf(false) }
    Surface(Modifier.fillMaxSize()) {
        when {
            tv.scan.hasResult || tv.scan.running && !tv.scan.detecting -> ScanProgress(tv)
            antenna || tv.scan.detecting -> AntennaPage(tv) { antenna = false }
            else -> ScanSettings(tv) { antenna = true }
        }
    }
}

private fun systemName(system: String) = when (system) {
    "dvbt" -> "Terrestrial (DVB-T/T2)"
    "dvbc" -> "Cable (DVB-C)"
    "dvbs" -> "Satellite (DVB-S/S2)"
    else -> system
}

private val modulations = listOf("256qam", "128qam", "64qam")

private fun number(text: String) = text.trim().replace(',', '.').toDoubleOrNull()

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun ScanSettings(tv: TvState, openAntenna: () -> Unit) {
    val systems = tv.scan.systems
    var chosen by rememberSaveable { mutableStateOf("") }
    val system = if (chosen in systems) chosen else systems.firstOrNull() ?: ""
    var country by rememberSaveable(system) { mutableStateOf(defaultCountry(system)) }
    var region by rememberSaveable(system, country) { mutableStateOf(regions(system, country).firstOrNull()?.value ?: "") }
    var vhf by rememberSaveable { mutableStateOf(false) }
    var frequency by rememberSaveable(system) { mutableStateOf("") }
    var symbolRate by rememberSaveable(system) { mutableStateOf(if (system == "dvbs") "22000" else "6900") }
    var modulation by rememberSaveable { mutableIntStateOf(0) }
    var antenna by remember { mutableStateOf(Core.antenna()) }
    var input by rememberSaveable { mutableIntStateOf(antenna.indexOfFirst { it.used }.coerceAtLeast(0)) }
    var ownTransponder by rememberSaveable { mutableStateOf(false) }
    var vertical by rememberSaveable { mutableIntStateOf(0) }

    val rate = symbolRate.trim().toIntOrNull()
    val options = when (system) {
        "dvbt" -> ScanOptions(system, region = region, vhf = vhf).takeIf { country.isEmpty() || region.isNotEmpty() }
        "dvbc" ->
            if (country.isNotEmpty())
                ScanOptions(system, region = region).takeIf { region.isNotEmpty() }
            else if (rate != null && (frequency.isBlank() || number(frequency) != null))
                ScanOptions(system, frequency = number(frequency) ?: 0.0, symbolRate = rate, modulation = modulations[modulation])
            else null
        "dvbs" ->
            if (!ownTransponder)
                ScanOptions(system, src = input + 1).takeIf { antenna.getOrNull(input)?.used == true }
            else if (rate != null && (number(frequency) ?: 0.0) > 0)
                ScanOptions(system, src = input + 1, frequency = number(frequency) ?: 0.0, symbolRate = rate,
                    polarization = if (vertical == 1) "v" else "h")
            else null
        else -> null
    }

    BackHandler { tv.closeSearch() }
    Column(Modifier.fillMaxSize().imePadding()) {
        TopAppBar(
            title = { Text("Search for channels") },
            navigationIcon = { IconButton({ tv.closeSearch() }) { Icon(Icons.Filled.Close, "Close") } },
            actions = { TextButton({ options?.let { tv.startSearch(it) } }, enabled = options != null) { Text("Start") } },
        )
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).navigationBarsPadding()) {
            if (systems.isEmpty())
                Footnote("The server does not say which tuners it has.", Modifier.padding(top = 16.dp))
            else
                Pick("Reception", systems.map { systemName(it) }, systems.indexOf(system)) { chosen = systems[it] }
            when (system) {
                "dvbt", "dvbc" -> {
                    val cable = system == "dvbc"
                    val countries = remember(system) { Core.scanCountries(system) }
                    val any = if (cable) "Other: enter a frequency" else "Any: search all channels"
                    Pick("Country", listOf(any) + countries.map { it.name }, countries.indexOfFirst { it.value == country } + 1) {
                        country = if (it == 0) "" else countries[it - 1].value
                    }
                    if (country.isNotEmpty()) {
                        val regions = remember(system, country) { regions(system, country) }
                        Pick(if (cable) "Provider" else "Region", regions.map { it.name },
                            regions.indexOfFirst { it.value == region }) { region = regions[it].value }
                        Footnote(
                            if (cable) "Starts from the known frequencies of the provider."
                            else "Starts from the known frequencies of the region. The data can be old; if nothing " +
                                "turns up, search all channels instead.",
                        )
                    } else if (cable) {
                        NumberField("Frequency, such as 346", "MHz", frequency) { frequency = it }
                        NumberField("Symbol rate", "kSym/s", symbolRate) { symbolRate = it }
                        Pick("Modulation", modulations.map { it.uppercase() }, modulation) { modulation = it }
                        Footnote("With a frequency, the search follows the network from there. Without one it tries " +
                            "every channel, which takes long.")
                    } else {
                        ListItem(trailingContent = { Switch(vhf, { vhf = it }) }) { Text("Include VHF (band III)") }
                        Footnote("Tries every channel of the UHF band, and of VHF if switched on.")
                    }
                }
                "dvbs" -> {
                    // Again after the antenna page.
                    LaunchedEffect(tv.scan) { antenna = Core.antenna() }
                    Pick("Input", antenna.mapIndexed { i, a -> "${i + 1}: " + if (a.used) Core.positionName(a.orbital) else "not set" },
                        input) { input = it }
                    ListItem(
                        onClick = openAntenna,
                        supportingContent = { Text("Which satellite each input receives") },
                    ) { Text("Antenna") }
                    ListItem(trailingContent = { Switch(ownTransponder, { ownTransponder = it }) }) {
                        Text("From a transponder I enter")
                    }
                    if (ownTransponder) {
                        NumberField("Frequency, such as 11494", "MHz", frequency) { frequency = it }
                        Pick("Polarisation", listOf("Horizontal", "Vertical"), vertical) { vertical = it }
                        NumberField("Symbol rate", "kSym/s", symbolRate) { symbolRate = it }
                    }
                    Footnote(
                        if (ownTransponder) "One known transponder is enough: the search follows the network from there."
                        else "Starts from the known transponders of the satellite and follows the network.",
                    )
                }
            }
            if (tv.scan.status.isNotEmpty())
                Text(tv.scan.status, Modifier.padding(16.dp), style = MaterialTheme.typography.bodyMedium)
            Footnote("TV stops during the search." + if (tv.channels.isEmpty()) "" else " Saving keeps your order, names " +
                "and favourites for channels already in the list. New channels go to the end.",
                Modifier.padding(vertical = 12.dp))
        }
    }
}

private fun regions(system: String, country: String) =
    if (country.isEmpty() || system != "dvbt" && system != "dvbc") emptyList() else Core.scanRegions(system, country)

private fun defaultCountry(system: String): String {
    if (system != "dvbt" && system != "dvbc")
        return ""
    val preferred = Core.scanDefaultCountry(system)
    return if (Core.scanCountries(system).any { it.value == preferred }) preferred else ""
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
            Row(Modifier.padding(top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                Text(scan.status, Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant)
                if (scan.running && scan.locked)
                    Text("Signal", style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.primary)
            }
            if (scan.running)
                Text("You can use other apps meanwhile.", Modifier.padding(top = 4.dp),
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

/**
 * Which satellite each input (src) of the server receives. What an input means (DiSEqC, Unicable, a rotor
 * position) is set up on the server.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun AntennaPage(tv: TvState, back: () -> Unit) {
    val busy = tv.scan.running
    val positions = remember { Core.satellitePositions() }
    var antenna by remember { mutableStateOf(Core.antenna()) }
    // Detecting changes it too.
    LaunchedEffect(tv.scan) { antenna = Core.antenna() }
    BackHandler { if (!busy) back() }
    Column(Modifier.fillMaxSize()) {
        TopAppBar(
            title = { Text("Antenna") },
            navigationIcon = {
                IconButton(back, enabled = !busy) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Back") }
            },
        )
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).navigationBarsPadding()) {
            antenna.forEachIndexed { i, a ->
                Pick("Input ${i + 1}", listOf("Not used") + positions.map { it.name },
                    if (a.used) positions.indexOfFirst { it.orbital == a.orbital } + 1 else 0,
                    enabled = !busy, details = listOf("") + positions.map { it.satellites },
                    shown = if (a.used) Core.positionName(a.orbital) else "Not used") {
                    Core.setAntenna(i + 1, AntennaInput(it > 0, if (it > 0) positions[it - 1].orbital else 0))
                    antenna = Core.antenna()
                }
            }
            Footnote("What each input means is set up on the server: DiSEqC, Unicable, a rotor position. Usually inputs " +
                "1 to 4 are DiSEqC A to D, and with a single LNB only input 1 is used.")
            Row(Modifier.padding(horizontal = 4.dp)) {
                TextButton({ Core.setInputCount(antenna.size + 1); antenna = Core.antenna() },
                    enabled = !busy && antenna.size < 255) { Text("Add input") }
                TextButton({ Core.setInputCount(antenna.size - 1); antenna = Core.antenna() },
                    enabled = !busy && antenna.size > 1) { Text("Remove last input") }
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
private fun Pick(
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
