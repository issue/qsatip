// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.automirrored.filled.VolumeOff
import androidx.compose.material.icons.automirrored.filled.VolumeUp
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.Button
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.LifecycleStartEffect

val SignalGood = Color(0xFF2E9E4F)
val SignalWeak = Color(0xFFD98A00)

/** Points a satellite dish: shows how well one transponder comes in while the dish is turned. */
@Composable
fun FinderScreen(tv: TvState) {
    // Kept while the finder runs, to choose something else afterwards.
    val choice = remember { FinderChoice() }
    Surface(Modifier.fillMaxSize()) {
        if (tv.finder.running) Finder(tv) else FinderSetup(tv, choice)
    }
}

private class FinderChoice {
    val antenna = Core.antenna()
    val satellites = Core.satellitePositions()
    var input by mutableIntStateOf(antenna.indexOfFirst { it.used }.coerceAtLeast(0))
        private set
    var satellite by mutableIntStateOf(0)
        private set
    var transponders by mutableStateOf(listOf<String>())
        private set
    var transponder by mutableIntStateOf(0)

    init { chooseInput(input) }

    fun chooseInput(input: Int) {
        this.input = input
        val set = antenna.getOrNull(input)?.takeIf { it.used }
        chooseSatellite(if (set == null) satellite else satellites.indexOfFirst { it.orbital == set.orbital }.coerceAtLeast(0))
    }

    fun chooseSatellite(satellite: Int) {
        this.satellite = satellite
        transponders = satellites.getOrNull(satellite)?.let { Core.finderTransponders(it.orbital) } ?: emptyList()
        transponder = 0
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun FinderSetup(tv: TvState, choice: FinderChoice) {
    BackHandler { tv.closeFinder() }
    Column(Modifier.fillMaxSize()) {
        TopAppBar(
            title = { Text(tr(R.string.signal_finder)) },
            navigationIcon = { IconButton({ tv.closeFinder() }) { Icon(Icons.Filled.Close, tr(R.string.close)) } },
        )
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).navigationBarsPadding()) {
            Pick(tr(R.string.satellite), choice.satellites.map { it.name }, choice.satellite,
                details = choice.satellites.map { it.satellites }) { choice.chooseSatellite(it) }
            Pick(tr(R.string.input), choice.antenna.indices.map { tr(R.string.input_x, it + 1) }, choice.input) { choice.chooseInput(it) }
            Pick(tr(R.string.transponder), choice.transponders, choice.transponder) { choice.transponder = it }
            Footnote(tr(R.string.shows_how_well_the_dish_receives))
            Footnote(tr(R.string.the_phone_needs_wi_fi_at))
            Button(
                { tv.startFinder(choice.input + 1, choice.satellites[choice.satellite].orbital, choice.transponder) },
                Modifier.fillMaxWidth().padding(16.dp),
                enabled = choice.transponders.isNotEmpty(),
            ) { Text(tr(R.string.start)) }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun Finder(tv: TvState) {
    val finder = tv.finder
    BackHandler { Core.stopFinder() }
    val view = LocalView.current
    DisposableEffect(Unit) {
        view.keepScreenOn = true
        onDispose { view.keepScreenOn = false }
    }
    val sound = remember { mutableStateOf<Tone?>(null) }
    // Not in the background, where nothing here is updated.
    LifecycleStartEffect(Unit) {
        val tone = Tone()
        sound.value = tone
        onStopOrDispose { tone.release() }
    }
    sound.value?.let { tone ->
        SideEffect { tone.set(finder.level, finder.phase == "found", tv.finderSound && finder.reported && !finder.checking) }
    }

    Column(Modifier.fillMaxSize()) {
        TopAppBar(
            title = { Text(tr(R.string.signal_finder)) },
            navigationIcon = {
                IconButton({ Core.stopFinder() }) { Icon(Icons.AutoMirrored.Filled.ArrowBack, tr(R.string.back)) }
            },
            actions = {
                IconButton({ tv.changeFinderSound(!tv.finderSound) }) {
                    if (tv.finderSound) Icon(Icons.AutoMirrored.Filled.VolumeUp, tr(R.string.turn_the_sound_off))
                    else Icon(Icons.AutoMirrored.Filled.VolumeOff, tr(R.string.turn_the_sound_on))
                }
            },
        )
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).navigationBarsPadding().padding(horizontal = 20.dp)) {
            Text(tr(R.string.x_input_x, finder.satellite, finder.input), style = MaterialTheme.typography.titleMedium)
            Text(finder.transponder, style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant)

            val colour = if (finder.phase == "found") SignalGood else SignalWeak
            Value(tr(R.string.signal), finder.level, finder.reported, 104.sp, 28.dp, colour, finder.best)
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(if (finder.best > 0) tr(R.string.best_so_far_x, finder.best) else "", Modifier.weight(1f),
                    style = MaterialTheme.typography.bodyLarge)
                TextButton({ Core.resetFinderBest() }, enabled = finder.best > 0) { Text(tr(R.string.reset)) }
            }
            Value(tr(R.string.quality), finder.quality, finder.reported, 44.sp, 14.dp, colour)
            Spacer(Modifier.height(20.dp))
            StatusBox(finder)
            Spacer(Modifier.height(12.dp))
            TextButton({ Core.checkSatellite() }, Modifier.align(Alignment.CenterHorizontally),
                enabled = !finder.checking && finder.phase != "waiting") { Text(tr(R.string.which_satellite_is_this)) }
        }
    }
}

/** Large, to read it at arm's length. */
@Composable
private fun Value(name: String, percent: Int, reported: Boolean, size: TextUnit, height: Dp, colour: Color, best: Int = 0) {
    Spacer(Modifier.height(16.dp))
    Text(name, style = MaterialTheme.typography.titleMedium)
    Text(if (reported) "$percent %" else "–", fontSize = size, lineHeight = size, fontWeight = FontWeight.Medium, maxLines = 1)
    Spacer(Modifier.height(8.dp))
    BoxWithConstraints(
        Modifier.fillMaxWidth().height(height).clip(RoundedCornerShape(height / 2))
            .background(MaterialTheme.colorScheme.surfaceVariant),
    ) {
        Box(Modifier.fillMaxHeight().width(maxWidth * (percent / 100f)).background(colour))
        if (best > 0)
            Box(Modifier.offset(x = (maxWidth - 4.dp) * (best / 100f)).fillMaxHeight().width(4.dp)
                .background(MaterialTheme.colorScheme.onSurface))
    }
}

@Composable
private fun StatusBox(finder: FinderState) {
    val (back, front) = when (finder.phase) {
        "found" -> Color(0xFFCDEED3) to Color(0xFF0B3D19)
        "signal", "past", "checked", "other" -> Color(0xFFFFE3B8) to Color(0xFF4A2C00)
        else -> MaterialTheme.colorScheme.surfaceVariant to MaterialTheme.colorScheme.onSurfaceVariant
    }
    // The height stays, so that the button below doesn't move.
    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(16.dp)).background(back).heightIn(min = 112.dp).padding(16.dp)) {
        Text(finder.title, color = front, style = MaterialTheme.typography.titleLarge)
        Text(finder.text, Modifier.padding(top = 4.dp), color = front, style = MaterialTheme.typography.bodyLarge)
        if (finder.checking) {
            Spacer(Modifier.height(10.dp))
            Progress(finder.checkProgress)
        }
    }
}
