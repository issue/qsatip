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
            title = { Text(tr(R.string.search_for_channels)) },
            navigationIcon = { IconButton({ tv.closeSearch() }) { Icon(Icons.Filled.Close, tr(R.string.close)) } },
            actions = { TextButton({ options?.let { tv.startSearch(it) } }, enabled = options != null) { Text(tr(R.string.start)) } },
        )
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).navigationBarsPadding()) {
            if (form.systems.isNotEmpty())
                Pick(tr(R.string.reception), form.systems.map { ScanForm.systemName(it) }, form.systems.indexOf(form.system)) {
                    form.chooseSystem(form.systems[it])
                }
            when (form.system) {
                "dvbt", "dvbc" -> {
                    val cable = form.system == "dvbc"
                    val any = if (cable) tr(R.string.other_enter_a_frequency) else tr(R.string.any_search_all_channels)
                    Pick(tr(R.string.country), listOf(any) + form.countries.map { it.name },
                        form.countries.indexOfFirst { it.value == form.country } + 1) {
                        form.chooseCountry(if (it == 0) "" else form.countries[it - 1].value)
                    }
                    if (form.country.isNotEmpty()) {
                        Pick(if (cable) tr(R.string.provider) else tr(R.string.region), form.regions.map { it.name },
                            form.regions.indexOfFirst { it.value == form.region }) { form.region = form.regions[it].value }
                    } else if (cable) {
                        NumberField(tr(R.string.frequency_such_as_346), "MHz", form.frequency) { form.frequency = it }
                        NumberField(tr(R.string.symbol_rate), "kSym/s", form.symbolRate) { form.symbolRate = it }
                        Pick(tr(R.string.modulation), ScanForm.modulations.map { it.uppercase() }, form.modulation) { form.modulation = it }
                    } else {
                        ListItem(trailingContent = { Switch(form.vhf, { form.vhf = it }) }) { Text(tr(R.string.include_vhf_band_iii)) }
                    }
                }
                "dvbs" -> {
                    Pick(tr(R.string.input), form.antenna.indices.map { "${it + 1}: ${form.satellite(it) ?: tr(R.string.not_set)}" }, form.input) {
                        form.input = it
                    }
                    ListItem(
                        onClick = openAntenna,
                        supportingContent = { Text(tr(R.string.which_satellite_each_input_receives)) },
                    ) { Text(tr(R.string.antenna)) }
                    ListItem(trailingContent = { Switch(form.ownTransponder, { form.ownTransponder = it }) }) {
                        Text(tr(R.string.from_a_transponder_i_enter))
                    }
                    if (form.ownTransponder) {
                        NumberField(tr(R.string.frequency_such_as_11494), "MHz", form.frequency) { form.frequency = it }
                        Pick(tr(R.string.polarisation), listOf(tr(R.string.horizontal), tr(R.string.vertical)), if (form.vertical) 1 else 0) { form.vertical = it == 1 }
                        NumberField(tr(R.string.symbol_rate), "kSym/s", form.symbolRate) { form.symbolRate = it }
                    }
                }
            }
            Footnote(form.explanation, Modifier.padding(top = 8.dp))
            if (tv.scan.status.isNotEmpty())
                Text(tv.scan.status, Modifier.padding(16.dp), style = MaterialTheme.typography.bodyMedium)
            Footnote(tr(R.string.tv_stops_during_the_search) + if (tv.channels.isEmpty()) "" else tr(R.string.saving_keeps_your_order_names_and),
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
            title = { Text(if (scan.running) tr(R.string.searching) else tr(R.string.channels_found)) },
            actions = {
                if (scan.running) {
                    TextButton({ Core.cancelScan() }) { Text(tr(R.string.stop)) }
                } else {
                    TextButton({ discarding = true }) { Text(tr(R.string.discard)) }
                    TextButton({ Core.saveScan(); tv.closeSearch() }, enabled = scan.tvCount + scan.radioCount > 0) {
                        Text(tr(R.string.save_x, scan.tvCount + scan.radioCount))
                    }
                }
            },
        )
        Column(Modifier.fillMaxWidth().padding(16.dp)) {
            Text(
                tr(R.string.x_tv_x_radio_on_x, scan.tvCount, scan.radioCount, scan.transponderCount),
                style = MaterialTheme.typography.titleMedium,
            )
            Spacer(Modifier.height(12.dp))
            Progress(scan.progress)
            Text(scan.status, Modifier.padding(top = 8.dp), style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant)
            if (scan.running) {
                val reported = scan.signalLevel > 0 || scan.signalQuality > 0
                Spacer(Modifier.height(12.dp))
                SignalBar(tr(R.string.signal), scan.signalLevel, scan.locked, reported)
                SignalBar(tr(R.string.quality), scan.signalQuality, scan.locked, reported)
            }
            if (scan.running)
                Text(tr(R.string.you_can_use_other_apps_meanwhile), Modifier.padding(top = 8.dp),
                    style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        HorizontalDivider()
        LazyColumn(Modifier.fillMaxSize().navigationBarsPadding()) {
            items(scan.found) { Text(it, Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp)) }
        }
    }
    if (discarding)
        Confirm(
            tr(R.string.discard_the_channels_found), tr(R.string.the_channel_list_stays_as_it), tr(R.string.discard),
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
            title = { Text(tr(R.string.antenna)) },
            navigationIcon = {
                IconButton(back, enabled = !busy) { Icon(Icons.AutoMirrored.Filled.ArrowBack, tr(R.string.back)) }
            },
        )
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).navigationBarsPadding()) {
            form.antenna.forEachIndexed { i, a ->
                Pick(tr(R.string.input_x, i + 1), listOf(tr(R.string.not_used)) + positions.map { it.name },
                    if (a.used) positions.indexOfFirst { it.orbital == a.orbital } + 1 else 0,
                    enabled = !busy, details = listOf("") + positions.map { it.satellites },
                    shown = form.satellite(i) ?: tr(R.string.not_used)) { form.setSatellite(i, positions.getOrNull(it - 1)) }
            }
            Footnote(tr(R.string.what_each_input_means_is_set))
            Row(Modifier.padding(horizontal = 4.dp)) {
                TextButton({ form.setInputs(form.antenna.size + 1) }, enabled = !busy && form.antenna.size < 255) { Text(tr(R.string.add_input)) }
                TextButton({ form.setInputs(form.antenna.size - 1) }, enabled = !busy && form.antenna.size > 1) { Text(tr(R.string.remove_last_input)) }
            }
            HorizontalDivider(Modifier.padding(vertical = 8.dp))
            if (tv.scan.detecting) {
                Column(Modifier.padding(16.dp)) {
                    Progress(tv.scan.progress)
                    Text(tv.scan.status, Modifier.padding(top = 8.dp), style = MaterialTheme.typography.bodyMedium)
                }
                TextButton({ Core.cancelScan() }, Modifier.padding(horizontal = 4.dp)) { Text(tr(R.string.stop)) }
            } else {
                TextButton({ tv.detectSatellites() }, Modifier.padding(horizontal = 4.dp), enabled = !busy) { Text(tr(R.string.detect_satellites)) }
                if (tv.scan.status.isNotEmpty())
                    Text(tv.scan.status, Modifier.padding(horizontal = 16.dp), style = MaterialTheme.typography.bodyMedium)
                Footnote(tr(R.string.tries_each_input_and_sets_the))
                TextButton({ tv.openFinder() }, Modifier.padding(horizontal = 4.dp), enabled = !busy) { Text(tr(R.string.signal_finder)) }
                Footnote(tr(R.string.helps_to_point_the_dish))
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
        confirmButton = { TextButton({ open = false }) { Text(tr(R.string.cancel)) } },
    )
}
