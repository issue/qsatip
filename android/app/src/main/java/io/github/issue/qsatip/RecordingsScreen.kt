// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.text.format.Formatter
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.FiberManualRecord
import androidx.compose.material.icons.filled.HourglassEmpty
import androidx.compose.material.icons.filled.PlayCircle
import androidx.compose.material.icons.filled.Schedule
import androidx.compose.material.icons.filled.Warning
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.LifecycleResumeEffect
import java.text.DateFormat
import java.util.Date

@OptIn(ExperimentalMaterial3Api::class, ExperimentalFoundationApi::class)
@Composable
fun RecordingsScreen(tv: TvState) {
    var menuFor by remember { mutableStateOf<Recording?>(null) }
    var renaming by remember { mutableStateOf<Recording?>(null) }
    var deleting by remember { mutableStateOf<Recording?>(null) }
    var saving by remember { mutableStateOf<Recording?>(null) }
    val context = LocalContext.current
    val saver = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument(RecordingProvider.TYPE)) { file ->
        val r = saving
        if (file != null && r != null)
            Export.toFile(context, r, file) { Toast.makeText(context, it, Toast.LENGTH_LONG).show() }
    }
    val mp4Saver = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("video/mp4")) { file ->
        val r = saving
        if (file != null && r != null)
            Export.mp4ToFile(context, r, file) { Toast.makeText(context, it, Toast.LENGTH_LONG).show() }
    }
    LaunchedEffect(Unit) { tv.readStorages() }
    var allowed by remember { mutableStateOf(true) }
    LifecycleResumeEffect(Unit) {
        allowed = tv.recordsWhileClosed
        onPauseOrDispose { }
    }
    val running = tv.recordings.filter { it.state == "recording" }
    val planned = tv.recordings.filter { it.state == "scheduled" }
    val finished = tv.recordings.filter { it.state != "recording" && it.state != "scheduled" }

    Column(Modifier.fillMaxSize()) {
        TopAppBar(title = { Text(tr(R.string.recordings)) })
        if (tv.recordings.isEmpty()) {
            EmptyState(
                tr(R.string.no_recordings),
                tr(R.string.record_what_plays_with_the_button),
            )
            return@Column
        }
        Export.job?.let { job ->
            Row(Modifier.fillMaxWidth().padding(start = 16.dp, end = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text(tr(R.string.saving_a_copy_of_x, job.title), style = MaterialTheme.typography.bodyMedium, maxLines = 1,
                        overflow = TextOverflow.Ellipsis)
                    LinearProgressIndicator({ job.progress }, Modifier.fillMaxWidth().padding(top = 6.dp))
                }
                TextButton({ Export.stop() }) { Text(tr(R.string.stop)) }
            }
        }
        LazyColumn(Modifier.fillMaxSize()) {
            for ((title, list) in listOf(tr(R.string.recording_now) to running, tr(R.string.planned) to planned, tr(R.string.recordings) to finished)) {
                if (list.isEmpty())
                    continue
                item(key = "header-$title") { SectionHeader(title) }
                items(list, key = { it.id }) { r ->
                    Box {
                        RecordingRow(r, tv.storageOf(r)?.let { it.name.ifEmpty { tr(R.string.this_device) } }, Modifier.combinedClickable(
                            onClick = { tv.play(r) },
                            onLongClick = { menuFor = r },
                        ))
                        DropdownMenu(menuFor == r, { menuFor = null }) {
                            RecordingMenu(tv, r, close = { menuFor = null }, save = { saving = it; saver.launch("${Export.name(it)}.ts") },
                                saveMp4 = { saving = it; mp4Saver.launch("${Export.name(it)}.mp4") }, rename = { renaming = it }, delete = { deleting = it })
                        }
                    }
                }
            }
            if (planned.isNotEmpty() && !allowed)
                item {
                    Footnote(tr(R.string.planned_recordings_only_start_while_qsatip), Modifier.padding(top = 12.dp))
                    TextButton({ tv.askRecordWhileClosed() }, Modifier.padding(horizontal = 4.dp)) { Text(tr(R.string.allow)) }
                }
        }
    }

    renaming?.let { r ->
        TextPrompt(tr(R.string.rename_recording), r.title, tr(R.string.rename), { Core.renameRecording(r.id, it) }, { renaming = null })
    }
    deleting?.let { r ->
        Confirm(tr(R.string.delete_x, r.title), tr(R.string.the_file_is_deleted_as_well), tr(R.string.delete_recording),
            { Core.removeRecording(r.id, true) }, { deleting = null })
    }
}

@Composable
private fun RecordingMenu(tv: TvState, r: Recording, close: () -> Unit, save: (Recording) -> Unit, saveMp4: (Recording) -> Unit,
    rename: (Recording) -> Unit, delete: (Recording) -> Unit) {
    val context = LocalContext.current
    if (r.playable)
        DropdownMenuItem(text = { Text(tr(R.string.play)) }, onClick = { close(); tv.play(r) })
    if (Export.job?.id == r.id)
        return
    if (r.files.isNotEmpty() && r.state != "recording") {
        DropdownMenuItem(text = { Text(tr(R.string.share)) }, onClick = { close(); Export.share(context, r) })
        if (Export.job == null)
            DropdownMenuItem(text = { Text(tr(R.string.save_a_copy)) }, onClick = { close(); save(r) })
        if (Export.job == null)
            DropdownMenuItem(text = { Text(tr(R.string.save_as_mp4)) }, onClick = { close(); saveMp4(r) })
    }
    if (r.state != "scheduled")
        DropdownMenuItem(text = { Text(tr(R.string.rename_2)) }, onClick = { close(); rename(r) })
    when (r.state) {
        "recording" -> DropdownMenuItem(text = { Text(tr(R.string.stop)) }, onClick = { Core.stopRecording(r.id); close() })
        "scheduled" -> DropdownMenuItem(text = { Text(tr(R.string.cancel_recording)) },
            onClick = { Core.removeRecording(r.id, false); close() })
        else -> {
            if ((r.state == "failed" || r.state == "missed") && r.endMs > System.currentTimeMillis())
                DropdownMenuItem(text = { Text(tr(R.string.try_again)) }, onClick = { Core.retryRecording(r.id); close() })
            DropdownMenuItem(text = { Text(tr(R.string.delete), color = MaterialTheme.colorScheme.error) }, onClick = { close(); delete(r) })
        }
    }
}

@Composable
private fun RecordingRow(r: Recording, place: String?, modifier: Modifier = Modifier) {
    val context = LocalContext.current
    Row(
        modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        val (icon, tint) = when (r.state) {
            "recording" -> (if (r.waiting) Icons.Filled.HourglassEmpty else Icons.Filled.FiberManualRecord) to MaterialTheme.colorScheme.error
            "scheduled" -> Icons.Filled.Schedule to MaterialTheme.colorScheme.onSurfaceVariant
            "done" -> Icons.Filled.PlayCircle to MaterialTheme.colorScheme.primary
            else -> Icons.Filled.Warning to Color(0xFFE08A00)
        }
        Icon(icon, null, Modifier.size(28.dp), tint = tint)
        Column(Modifier.weight(1f)) {
            Text(r.title, style = MaterialTheme.typography.bodyLarge, maxLines = 2, overflow = TextOverflow.Ellipsis)
            val details = buildList {
                add(r.channelName)
                add(DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(r.startMs.toLong())))
                val minutes = ((r.endMs - r.startMs) / 60000).toInt()
                if (minutes > 0) add("$minutes min")
                if (r.bytes > 0) add(Formatter.formatShortFileSize(context, r.bytes.toLong()))
                place?.let { add(it) }
            }.joinToString(" · ")
            Text(details, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 2)
            if (r.error.isNotEmpty() && r.state != "done")
                Text(r.error, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error, maxLines = 2)
        }
    }
}
