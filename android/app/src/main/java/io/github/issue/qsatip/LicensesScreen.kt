// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.content.Intent
import android.net.Uri
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.focusable
import androidx.compose.foundation.gestures.animateScrollBy
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.ListItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch

/** A part of the app from elsewhere; its licence texts are assets, from the repository's licenses folder. */
private class LicensedPart(
    val name: String,
    val version: String,
    val license: String,
    val source: String,
    val files: List<String>,
    val note: String? = null,
)

private const val SeeText = "see text"

private const val QtNote = "Qt's libraries are separate files in the app. To use a changed Qt, get the source of " +
    "QSatIP, build the core against that Qt with android/build-core.sh and build the app with Gradle; the README " +
    "says how."

private val appPart = LicensedPart(
    "qsatip and libsatip", "", "GPL-3.0-or-later", "https://github.com/issue/qsatip", listOf("GPL-3.0"),
    "Copyright 2026 Baris Altuncay.",
)

private val qtParts = listOf(
    LicensedPart(
        "Qt Core, Qt Network, Qt SQL", "6.12.1", "LGPL-3.0-only",
        "https://download.qt.io/archive/qt/6.12/6.12.1/single/qt-everywhere-src-6.12.1.tar.xz",
        listOf("LGPL-3.0", "GPL-3.0"), QtNote,
    ),
) + listOf(
    "BLAKE2" to "blake2", "Double Conversion" to "doubleconversion", "Easing Equations" to "easing",
    "forkfd" to "forkfd", "MD4" to "md4", "MD5" to "md5", "PCRE2" to "pcre2", "PCRE2 sljit" to "pcre2-sljit",
    "SHA-384, SHA-512 (RFC 6234)" to "rfc6234", "SHA-1" to "sha1", "SHA-3 endian" to "sha3-endian",
    "SHA-3 Keccak" to "sha3-keccak", "SipHash" to "siphash", "Apache Tika MIME types" to "tika-mimetypes",
    "TinyCBOR" to "tinycbor", "tl::expected" to "tlexpected",
    "Unicode Character Database" to "unicode-character-database", "Unicode CLDR" to "unicode-cldr",
    "zlib" to "zlib", "libpsl" to "libpsl", "Public Suffix List" to "psl-data", "SQLite" to "sqlite",
).map { (name, file) -> LicensedPart(name, "in Qt 6.12.1", SeeText, "", listOf("qt-$file")) }

private val playbackParts = listOf(
    LicensedPart(
        "FFmpeg", "9.1", "LGPL-2.1-or-later", "https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz",
        listOf("ffmpeg", "LGPL-2.1"), "Built without its GPL parts, by android/build-deps.sh.",
    ),
    LicensedPart(
        "OpenSSL", "3.6.5", "Apache-2.0", "https://github.com/openssl/openssl/releases/tag/openssl-3.6.5",
        listOf("Apache-2.0"), "For the channel logos, which come over HTTPS.",
    ),
    LicensedPart(
        "dash.js", "5.3.0", "BSD-3-Clause", "https://github.com/Dash-Industry-Forum/dash.js",
        listOf("dashjs", "Apache-2.0"),
    ),
)

private val androidParts = listOf(
    LicensedPart(
        "LLVM libc++", "from Android NDK r30", "Apache-2.0 WITH LLVM-exception",
        "https://github.com/llvm/llvm-project", listOf("llvm"),
    ),
    LicensedPart(
        "Jetpack Compose and AndroidX", "Compose BOM 2026.12.00", "Apache-2.0",
        "https://android.googlesource.com/platform/frameworks/support", listOf("Apache-2.0"),
    ),
    LicensedPart(
        "Material Symbols", "in Compose", "Apache-2.0", "https://github.com/google/material-design-icons",
        listOf("Apache-2.0"),
    ),
    LicensedPart(
        "Kotlin standard library", "2.5.0", "Apache-2.0", "https://github.com/JetBrains/kotlin",
        listOf("Apache-2.0"),
    ),
)

private val dataParts = listOf(
    LicensedPart(
        "dtv-scan-tables", "snapshot of 2026-06-28", "GPL-2.0 and LGPL-2.1",
        "https://git.linuxtv.org/dtv-scan-tables.git", listOf("GPL-2.0", "LGPL-2.1"),
        "Tuning data for the channel search.",
    ),
)

@Composable
fun LicensesPage(back: () -> Unit) {
    var open by remember { mutableStateOf<LicensedPart?>(null) }
    BackHandler(enabled = open != null) { open = null }
    open?.let { LicensePage(it) { open = null } } ?: LicenseList(back) { open = it }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun LicenseList(back: () -> Unit, open: (LicensedPart) -> Unit) {
    Column(Modifier.fillMaxSize()) {
        TopAppBar(
            title = { Text("Licenses") },
            navigationIcon = { IconButton(back) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Back") } },
        )
        LazyColumn(Modifier.fillMaxSize()) {
            item { Row(appPart, open) }
            item {
                Footnote("QSatIP is free software: you can share and change it under the GNU General Public " +
                    "License, version 3 or later.")
            }
            item { SectionHeader("Qt") }
            items(qtParts) { Row(it, open) }
            item { Footnote(QtNote) }
            item { SectionHeader("Playback") }
            items(playbackParts) { Row(it, open) }
            item { SectionHeader("Android") }
            items(androidParts) { Row(it, open) }
            item { SectionHeader("Data") }
            items(dataParts) { Row(it, open) }
            item { Footnote("", Modifier.padding(bottom = 24.dp)) }
        }
    }
}

@Composable
private fun Row(part: LicensedPart, open: (LicensedPart) -> Unit) {
    ListItem(
        onClick = { open(part) },
        supportingContent = {
            val details = listOf(part.version, part.license).filter { it.isNotEmpty() && it != SeeText }
            if (details.isNotEmpty()) Text(details.joinToString(" · "))
        },
    ) { Text(part.name) }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun LicensePage(part: LicensedPart, back: () -> Unit) {
    val context = LocalContext.current
    val texts = remember(part) {
        part.files.distinct().map { name ->
            reflow(context.assets.open("$name.txt").bufferedReader().use { it.readText() })
        }
    }
    Column(Modifier.fillMaxSize()) {
        TopAppBar(
            title = { Text(part.name) },
            navigationIcon = { IconButton(back) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Back") } },
        )
        // For a remote or a keyboard: up and down scroll the text.
        val list = rememberLazyListState()
        val scope = rememberCoroutineScope()
        val focus = remember { FocusRequester() }
        LaunchedEffect(Unit) { focus.requestFocus() }
        val step = with(LocalDensity.current) { 200.dp.toPx() }
        LazyColumn(
            Modifier.fillMaxSize().padding(horizontal = 16.dp).focusRequester(focus).onKeyEvent {
                val by = when (it.key) {
                    Key.DirectionDown -> step
                    Key.DirectionUp -> -step
                    else -> return@onKeyEvent false
                }
                if (it.type == KeyEventType.KeyDown)
                    scope.launch { list.animateScrollBy(by) }
                true
            }.focusable(),
            state = list,
        ) {
            if (part.license != SeeText)
                item { ListItem(trailingContent = { Text(part.license) }) { Text("License") } }
            if (part.version.isNotEmpty())
                item { ListItem(trailingContent = { Text(part.version) }) { Text("Version") } }
            if (part.source.isNotEmpty()) {
                item {
                    TextButton({ context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(part.source))) }) {
                        Text("Source code")
                    }
                }
            }
            part.note?.let { note ->
                item { Text(note, Modifier.padding(vertical = 8.dp), style = MaterialTheme.typography.bodyMedium) }
            }
            // Paragraph by paragraph, so a long licence scrolls smoothly.
            texts.forEach { text ->
                item { HorizontalDivider(Modifier.padding(vertical = 12.dp)) }
                items(text.split("\n\n")) { paragraph ->
                    SelectionContainer {
                        Text(paragraph, Modifier.padding(bottom = 8.dp), style = MaterialTheme.typography.bodySmall)
                    }
                }
            }
            item { Footnote("", Modifier.padding(bottom = 24.dp)) }
        }
    }
}

/**
 * The texts break their lines for 80 columns; a phone wraps them better
 * itself. Paragraphs, list items and underlines stay as they are.
 */
private fun reflow(text: String): String {
    val out = mutableListOf<String>()
    var paragraph = ""
    fun flush() {
        if (paragraph.isNotEmpty()) out += paragraph
        paragraph = ""
    }
    val item = Regex("""^([0-9]+|[a-z])[.)] """)
    for (raw in text.replace("\r", "").split("\n")) {
        val line = raw.trim()
        if (line.isEmpty()) {
            flush()
            out += ""
            continue
        }
        val underline = line.all { it in "-=*_" }
        if (underline || line[0] in "-*•(|" || item.containsMatchIn(line))
            flush()
        if (underline) {
            out += line
            continue
        }
        paragraph = if (paragraph.isEmpty()) line else "$paragraph $line"
    }
    flush()
    return out.joinToString("\n").replace(Regex("""\n{3,}"""), "\n\n").replace(Regex(""" {2,}"""), " ")
}
