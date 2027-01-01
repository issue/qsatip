// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.content.ContentProvider
import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.database.Cursor
import android.database.MatrixCursor
import android.net.Uri
import android.os.Environment
import android.os.Handler
import android.os.HandlerThread
import android.os.ParcelFileDescriptor
import android.os.ProxyFileDescriptorCallback
import android.os.storage.StorageManager
import android.provider.DocumentsContract
import android.provider.OpenableColumns
import android.system.ErrnoException
import android.system.Os
import android.system.OsConstants
import android.util.Log
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import java.io.File
import java.io.FileInputStream
import java.io.FileNotFoundException
import java.io.FileOutputStream
import java.io.IOException
import java.io.RandomAccessFile
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.concurrent.thread

/** Copies or moves a recording to a drive, or to a file the user chose. One at a time. */
object Export {
    data class Job(val id: String, val title: String, val moving: Boolean, val progress: Float)

    /** What is being copied, on the main thread. */
    var job by mutableStateOf<Job?>(null)
        private set

    /** FAT32, the usual format of USB drives, takes no larger files. */
    private const val FILE_LIMIT = (1L shl 32) - 1
    private const val BLOCK = 1 shl 20
    private val TOO_LARGE get() = tr(R.string.over_4_gb_too_large_for)

    private val main = Handler(android.os.Looper.getMainLooper())
    @Volatile private var stopped = false

    private class Failed(message: String) : IOException(message)

    /** The name a copy gets: the title, with the date where that is only the channel. */
    fun name(r: Recording): String {
        val date = SimpleDateFormat("yyyy-MM-dd HHmm", Locale.ROOT).format(Date(r.startMs.toLong()))
        val clean = r.title.replace(Regex("[\\\\/:*?\"<>|\\p{Cntrl}]"), "_").trim(' ', '.').take(80).trim()
        return if (clean.isEmpty() || r.title == r.channelName) "$clean $date".trim() else clean
    }

    fun stop() {
        stopped = true
    }

    /** [done] gets what to tell the user, on the main thread. */
    fun toFolder(context: Context, recording: Recording, folder: String, move: Boolean, done: (String) -> Unit) =
        run(context, recording, move, done) {
            val files = recording.files.map(::File)
            val size = files.sumOf { it.length() }
            val target = File(folder)
            target.mkdirs()
            if (!target.isDirectory)
                throw Failed(tr(R.string.the_drive_isnt_connected))
            // Left when a drive was pulled out during a copy.
            target.listFiles { file -> file.name.endsWith(".copy") }?.forEach { it.delete() }
            if (target.usableSpace < size + BLOCK)
                throw Failed(tr(R.string.not_enough_space_on_the_drive))
            val name = freeName(target, if (move) files.first().nameWithoutExtension else name(recording))
            val made = mutableListOf<File>()
            try {
                // Under another name until complete, so that a cut-off copy isn't taken for a recording.
                var out: FileOutputStream? = null
                var room = 0L
                fun close() = out?.let { it.fd.sync(); it.close() }
                try {
                    read(files, size) { data, count ->
                        var at = 0
                        while (at < count) {
                            if (room == 0L) {
                                close()
                                val part = if (made.isEmpty()) "$name.ts" else "${name}_part${made.size + 1}.ts"
                                made += File(target, "$part.copy")
                                out = FileOutputStream(made.last())
                                room = FILE_LIMIT
                            }
                            val n = minOf(room, (count - at).toLong()).toInt()
                            out!!.write(data, at, n)
                            at += n
                            room -= n
                        }
                    }
                } finally {
                    close()
                }
                for (i in made.indices) {
                    val whole = File(made[i].path.removeSuffix(".copy"))
                    if (!made[i].renameTo(whole))
                        throw IOException("can't rename ${made[i]}")
                    made[i] = whole
                }
                val about = File("${files.first().path}.json")
                if (about.exists())
                    about.copyTo(File("${made.first().path}.json").also { made += it }, overwrite = true)
                if (move && !Core.recordingMoved(recording.id, made.first().path))
                    throw Failed(tr(R.string.the_recording_is_in_use))
                if (!move)
                    Core.recordingCopied(recording.id, made.first().path)
            } catch (e: Exception) {
                made.forEach { it.delete() }
                throw e
            }
        }

    /** To a file from Android's own save page. */
    fun toFile(context: Context, recording: Recording, file: Uri, done: (String) -> Unit) =
        run(context, recording, false, done) {
            try {
                val files = recording.files.map(::File)
                val out = context.contentResolver.openFileDescriptor(file, "wt") ?: throw IOException("no file")
                if (isTooLarge(recording, 1.0, pathOf(out))) {
                    out.close()
                    throw Failed(TOO_LARGE)
                }
                ParcelFileDescriptor.AutoCloseOutputStream(out).use { read(files, files.sumOf { it.length() }) { data, count -> it.write(data, 0, count) } }
            } catch (e: Exception) {
                runCatching { DocumentsContract.deleteDocument(context.contentResolver, file) }
                throw e
            }
        }

    /** As an MP4 on a drive. */
    fun mp4ToFolder(context: Context, recording: Recording, folder: String, done: (String) -> Unit) =
        run(context, recording, false, done) {
            val target = File(folder)
            target.mkdirs()
            if (!target.isDirectory)
                throw Failed(tr(R.string.the_drive_isnt_connected))
            if (isTooLarge(recording, 0.95, target.path))
                throw Failed(tr(R.string.over_4_gb_too_large_for_2))
            target.listFiles { file -> file.name.endsWith(".copy") }?.forEach { it.delete() }
            if (target.usableSpace < recording.files.sumOf { File(it).length() })
                throw Failed(tr(R.string.not_enough_space_on_the_drive))
            val name = name(recording)
            val whole = generateSequence(1) { it + 1 }
                .map { File(target, if (it == 1) "$name.mp4" else "$name ($it).mp4") }.first { !it.exists() }
            val made = File("${whole.path}.copy")
            try {
                ParcelFileDescriptor.open(made, ParcelFileDescriptor.MODE_READ_WRITE or ParcelFileDescriptor.MODE_CREATE or
                    ParcelFileDescriptor.MODE_TRUNCATE).use { mp4(recording, it); it.fileDescriptor.sync() }
                if (!made.renameTo(whole))
                    throw IOException("can't rename $made")
            } catch (e: Exception) {
                made.delete()
                throw e
            }
        }

    /** As an MP4 in a file from Android's own save page. */
    fun mp4ToFile(context: Context, recording: Recording, file: Uri, done: (String) -> Unit) =
        run(context, recording, false, done) {
            try {
                val out = context.contentResolver.openFileDescriptor(file, "rwt") ?: throw IOException("no file")
                out.use {
                    if (isTooLarge(recording, 0.95, pathOf(it)))
                        throw Failed(TOO_LARGE)
                    mp4(recording, it)
                }
            } catch (e: Exception) {
                runCatching { DocumentsContract.deleteDocument(context.contentResolver, file) }
                throw e
            }
        }

    /** Known before the work begins. An MP4 is at least 5 % smaller than the recording, a [share] of 0.95. */
    private fun isTooLarge(recording: Recording, share: Double, path: String) =
        recording.files.sumOf { File(it).length() } * share > FILE_LIMIT && isFat(path)

    private fun pathOf(file: ParcelFileDescriptor) =
        runCatching { Os.readlink("/proc/self/fd/${file.fd}") }.getOrDefault("")

    /** Whether the file or folder is on a FAT32 drive; false when it can't be told. */
    private fun isFat(path: String): Boolean {
        val drive = Regex("^/(?:storage|mnt/media_rw)/([^/]+)").find(path)?.groupValues?.get(1) ?: return false
        return runCatching {
            File("/proc/self/mounts").readLines().map { it.split(' ') }
                .any { it.size > 2 && it[1] == "/mnt/media_rw/$drive" && it[2] in listOf("vfat", "msdos") }
        }.getOrDefault(false)
    }

    private fun mp4(recording: Recording, file: ParcelFileDescriptor) {
        // In the order of Mp4Result in player/mp4.h.
        when (nativeMp4(recording.file, file.fd, recording.title)) {
            0 -> return
            1 -> throw IOException("stopped")
            2 -> throw Failed(tr(R.string.not_enough_space_on_the_drive))
            3 -> throw Failed(TOO_LARGE)
            4 -> throw Failed(tr(R.string.this_channels_video_cant_go_into))
            else -> throw IOException("no MP4")
        }
    }

    private external fun nativeMp4(recording: String, fd: Int, title: String): Int

    /** Called while the MP4 is written; false stops it. */
    @Suppress("unused")
    private fun goOn(progress: Double): Boolean {
        show(progress)
        return !stopped
    }

    private var shown = 0

    private fun show(progress: Double) {
        val percent = (progress * 100).toInt()
        if (percent == shown)
            return
        shown = percent
        main.post { job = job?.copy(progress = percent / 100f) }
    }

    private fun run(context: Context, recording: Recording, move: Boolean, done: (String) -> Unit, work: () -> Unit) {
        if (job != null)
            return
        val app = context.applicationContext
        stopped = false
        shown = 0
        job = Job(recording.id, recording.title, move, 0f)
        // Goes on with the app closed, as recordings do.
        RecordingService.update(app)
        thread(name = "export") {
            val result = try {
                work()
                if (move) tr(R.string.moved_x, recording.title) else tr(R.string.copied_x, recording.title)
            } catch (e: Exception) {
                Log.w("qsatip", "export: $e")
                when {
                    stopped -> tr(R.string.stopped)
                    e is Failed -> e.message!!
                    (e.cause as? ErrnoException)?.errno == OsConstants.ENOSPC -> tr(R.string.not_enough_space_on_the_drive)
                    else -> tr(R.string.x_couldnt_be_copied, recording.title)
                }
            }
            main.post {
                job = null
                RecordingService.update(app)
                done(result)
            }
        }
    }

    private fun read(files: List<File>, size: Long, write: (ByteArray, Int) -> Unit) {
        val data = ByteArray(BLOCK)
        var total = 0L
        for (file in files) {
            FileInputStream(file).use { input ->
                while (true) {
                    if (stopped)
                        throw IOException("stopped")
                    val n = input.read(data)
                    if (n < 0)
                        break
                    write(data, n)
                    total += n
                    if (size > 0)
                        show(total.toDouble() / size)
                }
            }
        }
        if (total != size || size == 0L)
            throw IOException("read $total of $size bytes")
    }

    private fun freeName(folder: File, name: String): String {
        fun taken(n: String) = File(folder, "$n.ts").exists() || File(folder, "${n}_part2.ts").exists()
        return generateSequence(1) { it + 1 }.map { if (it == 1) name else "$name ($it)" }.first { !taken(it) }
    }

    /** Opens Android's share page for it. */
    fun share(context: Context, recording: Recording) {
        val file = RecordingProvider.uri(context, recording.file, "${name(recording)}.ts")
        val send = Intent(Intent.ACTION_SEND).setType(RecordingProvider.TYPE)
            .putExtra(Intent.EXTRA_STREAM, file)
            .putExtra(Intent.EXTRA_TITLE, recording.title)
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        send.clipData = android.content.ClipData.newRawUri(recording.title, file)
        context.startActivity(Intent.createChooser(send, null))
    }
}

/** Gives a shared recording to the other app, as one file even when it is kept in several. */
class RecordingProvider : ContentProvider() {
    companion object {
        const val TYPE = "video/mp2t"

        fun uri(context: Context, file: String, name: String): Uri = Uri.Builder().scheme("content")
            .authority("${context.packageName}.recordings").appendPath(file)
            .appendQueryParameter("name", name).build()
    }

    private val handler by lazy { Handler(HandlerThread("shared").apply { start() }.looper) }

    override fun onCreate() = true

    /** The recording's files; only from the app's own folders. */
    private fun files(uri: Uri): List<File> {
        val context = context ?: throw FileNotFoundException()
        val first = File(uri.lastPathSegment ?: throw FileNotFoundException()).canonicalFile
        val folders = context.getExternalFilesDirs(Environment.DIRECTORY_MOVIES).filterNotNull()
        if (first.extension != "ts" || folders.none { first.startsWith(it.canonicalFile) } || !first.isFile)
            throw FileNotFoundException()
        val more = generateSequence(2) { it + 1 }
            .map { File(first.parentFile, "${first.nameWithoutExtension}_part$it.ts") }.takeWhile { it.isFile }
        return listOf(first) + more
    }

    override fun openFile(uri: Uri, mode: String): ParcelFileDescriptor {
        if (mode != "r")
            throw FileNotFoundException("read only")
        val files = files(uri)
        if (files.size == 1)
            return ParcelFileDescriptor.open(files[0], ParcelFileDescriptor.MODE_READ_ONLY)
        val parts = files.map { RandomAccessFile(it, "r") }
        val sizes = parts.map { it.length() }
        return context!!.getSystemService(StorageManager::class.java).openProxyFileDescriptor(
            ParcelFileDescriptor.MODE_READ_ONLY, object : ProxyFileDescriptorCallback() {
                override fun onGetSize() = sizes.sum()
                override fun onRead(offset: Long, size: Int, data: ByteArray): Int {
                    var start = 0L
                    var done = 0
                    for ((i, part) in parts.withIndex()) {
                        while (done < size && offset + done >= start && offset + done < start + sizes[i]) {
                            part.seek(offset + done - start)
                            val n = try {
                                part.read(data, done, minOf(size - done.toLong(), start + sizes[i] - offset - done).toInt())
                            } catch (e: IOException) {
                                throw ErrnoException("read", OsConstants.EIO, e)
                            }
                            if (n <= 0)
                                return done
                            done += n
                        }
                        start += sizes[i]
                    }
                    return done
                }
                override fun onRelease() = parts.forEach { it.close() }
            }, handler)
    }

    override fun query(uri: Uri, projection: Array<String>?, selection: String?, args: Array<String>?, sort: String?): Cursor {
        val files = files(uri)
        val columns = projection ?: arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE)
        return MatrixCursor(columns).apply {
            addRow(columns.map {
                when (it) {
                    OpenableColumns.DISPLAY_NAME -> uri.getQueryParameter("name") ?: files.first().name
                    OpenableColumns.SIZE -> files.sumOf { f -> f.length() }
                    else -> null
                }
            })
        }
    }

    override fun getType(uri: Uri) = TYPE
    override fun insert(uri: Uri, values: ContentValues?) = null
    override fun update(uri: Uri, values: ContentValues?, selection: String?, args: Array<String>?) = 0
    override fun delete(uri: Uri, selection: String?, args: Array<String>?) = 0
}
