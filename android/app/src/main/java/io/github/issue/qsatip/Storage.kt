// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.content.Context
import android.os.Environment
import android.os.storage.StorageManager

/** A place for recordings. [name] is empty for the device's own storage. */
data class Storage(val name: String, val folder: String, val free: Long)

/** The device's own storage first, then the drives and cards that are there now. */
fun storages(context: Context): List<Storage> {
    val manager = context.getSystemService(StorageManager::class.java)
    // The app may write to its own folder on each without asking.
    return context.getExternalFilesDirs(Environment.DIRECTORY_MOVIES).filterNotNull().map { dir ->
        val own = Environment.isExternalStorageEmulated(dir)
        val name = if (own) "" else manager.getStorageVolume(dir)?.getDescription(context) ?: tr(R.string.drive)
        Storage(name, "${dir.path}/qsatip", dir.usableSpace)
    }
}
