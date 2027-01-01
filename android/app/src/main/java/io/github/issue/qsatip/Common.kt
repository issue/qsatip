// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.graphics.BitmapFactory
import android.net.Uri
import android.util.LruCache
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Lock
import androidx.compose.material.icons.filled.Star
import androidx.compose.material.icons.filled.VisibilityOff
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

private val logoCache = LruCache<String, ImageBitmap>(200)

/** A logo from a file URL, kept in memory once loaded. */
private fun logoImage(url: String): ImageBitmap? {
    logoCache.get(url)?.let { return it }
    val path = Uri.parse(url).path ?: return null
    val image = BitmapFactory.decodeFile(path)?.asImageBitmap() ?: return null
    logoCache.put(url, image)
    return image
}

/** The channel's logo, or its initials on a steady colour. */
@Composable
fun ChannelBadge(channel: Channel, modifier: Modifier = Modifier) {
    val shape = RoundedCornerShape(8.dp)
    val logo = channel.logo.takeIf { it.isNotEmpty() }?.let { remember(it) { logoImage(it) } }
    Box(modifier.size(48.dp, 36.dp).clip(shape), contentAlignment = Alignment.Center) {
        if (logo != null) {
            Box(Modifier.fillMaxSize().background(Color(0xFFE8E8EC)))
            Image(logo, null, Modifier.fillMaxSize().padding(4.dp))
        } else {
            Box(Modifier.fillMaxSize().background(badgeColour(channel.name)))
            Text(
                channel.initials,
                color = Color.White,
                style = MaterialTheme.typography.labelMedium,
                fontWeight = FontWeight.Bold,
            )
        }
    }
}

private fun badgeColour(name: String): Color {
    val hues = floatArrayOf(0f, 0.08f, 0.15f, 0.33f, 0.45f, 0.55f, 0.62f, 0.75f, 0.85f, 0.93f)
    val sum = name.sumOf { it.code }
    return Color.hsv(hues[sum % hues.size] * 360f, 0.55f, 0.7f)
}

@Composable
fun ChannelRow(channel: Channel, current: Boolean, modifier: Modifier = Modifier) {
    Row(
        modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp).alpha(if (channel.hidden) 0.5f else 1f),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        ChannelBadge(channel)
        Column(Modifier.weight(1f)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                Text(
                    channel.name,
                    style = MaterialTheme.typography.bodyLarge,
                    fontWeight = if (current) FontWeight.SemiBold else FontWeight.Normal,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f, fill = false),
                )
                if (channel.hd)
                    Text("HD", style = MaterialTheme.typography.labelSmall, fontWeight = FontWeight.Bold,
                        color = MaterialTheme.colorScheme.onSurfaceVariant)
                if (channel.scrambled)
                    SmallIcon(Icons.Filled.Lock, MaterialTheme.colorScheme.onSurfaceVariant)
                if (channel.favourite)
                    SmallIcon(Icons.Filled.Star, Color(0xFFF2C200))
                if (channel.hidden)
                    SmallIcon(Icons.Filled.VisibilityOff, MaterialTheme.colorScheme.onSurfaceVariant)
            }
            if (channel.nowTitle.isNotEmpty()) {
                Text(
                    channel.nowTitle,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                if (channel.nowProgress >= 0) {
                    Spacer(Modifier.height(4.dp))
                    Progress(channel.nowProgress)
                }
            }
        }
        if (channel.number > 0)
            Text(
                channel.number.toString(),
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.outline,
            )
    }
}

@Composable
fun Progress(value: Double, modifier: Modifier = Modifier) {
    LinearProgressIndicator(
        progress = { value.toFloat().coerceIn(0f, 1f) },
        modifier = modifier.fillMaxWidth().height(3.dp),
        color = MaterialTheme.colorScheme.onSurfaceVariant,
        trackColor = MaterialTheme.colorScheme.surfaceVariant,
        drawStopIndicator = {},
        gapSize = 0.dp,
    )
}

@Composable
private fun SmallIcon(icon: ImageVector, tint: Color) {
    Icon(icon, null, Modifier.size(14.dp), tint = tint)
}

/** A screen's message for when there is nothing to show. */
@Composable
fun EmptyState(title: String, text: String, modifier: Modifier = Modifier, action: (@Composable () -> Unit)? = null) {
    Column(
        modifier.fillMaxSize().padding(32.dp),
        verticalArrangement = Arrangement.Center,
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Text(title, style = MaterialTheme.typography.titleMedium, textAlign = TextAlign.Center,
            color = MaterialTheme.colorScheme.onSurface)
        Spacer(Modifier.height(8.dp))
        Text(text, style = MaterialTheme.typography.bodyMedium, textAlign = TextAlign.Center,
            color = MaterialTheme.colorScheme.onSurfaceVariant)
        if (action != null) {
            Spacer(Modifier.height(16.dp))
            action()
        }
    }
}

/** Asks for a name. */
@Composable
fun TextPrompt(
    title: String,
    initial: String,
    confirm: String,
    onDone: (String) -> Unit,
    onDismiss: () -> Unit,
    message: String = "",
    label: String = tr(R.string.name),
    number: Boolean = false,
) {
    // The cursor at the end, to add to the name or delete from it.
    var text by remember { mutableStateOf(TextFieldValue(initial, TextRange(initial.length))) }
    val done = { onDone(text.text); onDismiss() }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = {
            Column {
                if (message.isNotEmpty()) {
                    Text(message, style = MaterialTheme.typography.bodyMedium)
                    Spacer(Modifier.height(12.dp))
                }
                OutlinedTextField(text, { text = it }, singleLine = true, label = { Text(label) },
                    keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done,
                        keyboardType = if (number) KeyboardType.Decimal else KeyboardType.Text),
                    keyboardActions = KeyboardActions(onDone = { done() }))
            }
        },
        confirmButton = { TextButton(done) { Text(confirm) } },
        dismissButton = { TextButton(onDismiss) { Text(tr(R.string.cancel)) } },
    )
}

/** Asks before something that can't be undone. */
@Composable
fun Confirm(title: String, text: String, confirm: String, onConfirm: () -> Unit, onDismiss: () -> Unit) {
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = { Text(text) },
        confirmButton = {
            TextButton({ onConfirm(); onDismiss() }) { Text(confirm, color = MaterialTheme.colorScheme.error) }
        },
        dismissButton = { TextButton(onDismiss) { Text(tr(R.string.cancel)) } },
    )
}

@Composable
fun SectionHeader(text: String, modifier: Modifier = Modifier) {
    Text(
        text,
        modifier.fillMaxWidth().padding(start = 16.dp, end = 16.dp, top = 16.dp, bottom = 4.dp),
        style = MaterialTheme.typography.labelLarge,
        color = MaterialTheme.colorScheme.primary,
    )
}

@Composable
fun Footnote(text: String, modifier: Modifier = Modifier) {
    Text(
        text,
        modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 4.dp),
        style = MaterialTheme.typography.bodySmall,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
    )
}

/** Width for a time column, so titles line up. */
val TimeColumn = Modifier.width(72.dp)
