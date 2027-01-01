// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.app.AlarmManager
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.graphics.drawable.Icon
import android.net.Uri
import android.net.wifi.WifiManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.PowerManager
import android.provider.Settings
import android.util.Log
import java.util.concurrent.Executors

/**
 * Runs while something is recorded or copied, the guide updates or channels are searched, so that it goes
 * on with the app closed. An alarm starts it before each planned recording, and it starts the core when the app isn't running.
 */
class RecordingService : Service() {
    companion object {
        private const val TAG = "qsatip"
        private const val CHANNEL = "progress"
        private const val NOTIFICATION = 2
        private const val ACTION_STOP = "io.github.issue.qsatip.STOP_RECORDING"
        private const val ACTION_STOP_WORK = "io.github.issue.qsatip.STOP_WORK"
        private const val DUE = "recordingDue"
        /** Time to find the server before a recording begins. */
        private const val EARLY = 90_000L

        private val main = Handler(Looper.getMainLooper())
        private val reader = Executors.newSingleThreadExecutor()
        private var instance: RecordingService? = null
        private var reading = false
        private var changed = false
        private var work: Work? = null
        private var alarm = 0L

        /** A guide update or a channel search. */
        private data class Work(val title: String, val text: String, val percent: Int, val running: Boolean = true)

        private fun currentWork(): Work? {
            val guide = Core.guideUpdate()
            if (guide.running)
                return Work(tr(R.string.updating_the_guide), guide.status, (guide.progress * 100).toInt())
            val scan = Core.scanState()
            val found = tr(R.string.x_tv_and_x_radio_channels, scan.tvCount, scan.radioCount)
            return when {
                scan.detecting -> Work(tr(R.string.detecting_satellites), scan.status, (scan.progress * 100).toInt())
                scan.running -> Work(tr(R.string.searching_for_channels), found, (scan.progress * 100).toInt())
                // Android may end the app without the service, and what was found with it.
                scan.hasResult -> Work(tr(R.string.channel_search_finished), tr(R.string.x_tap_to_save_them, found), 100, running = false)
                else -> null
            }
        }

        /** Called when the recordings, the guide or the channel search change, on the main thread. */
        fun update(context: Context) {
            if (reading) {
                changed = true
                return
            }
            reading = true
            changed = false
            reader.execute {
                val plan = Core.recordingPlan()
                val current = currentWork()
                main.post {
                    reading = false
                    work = current
                    follow(context, plan)
                    if (changed)
                        update(context)
                }
            }
        }

        private fun follow(context: Context, plan: RecordingPlan) {
            val next = plan.nextMs.toLong()
            // For after a restart of the device. A running one is due at once.
            val due = if (plan.running.isNotEmpty()) 1L else next
            val settings = settings(context)
            if (settings.getLong(DUE, 0) != due)
                settings.edit().putLong(DUE, due).apply()
            val soon = next > 0 && next - EARLY <= System.currentTimeMillis() + 5000
            if (!soon)
                setAlarm(context, next)
            val running = instance
            val copying = Export.job
            val needed = soon || plan.running.isNotEmpty() || copying != null || work != null
            when {
                running == null -> if (needed) start(context)
                needed -> running.show(plan.running, copying)
                else -> running.stopSelf()
            }
        }

        private fun start(context: Context) {
            // Android refuses it in the background, except after an alarm or a restart.
            runCatching { context.startForegroundService(Intent(context, RecordingService::class.java)) }
                .onFailure { Log.w(TAG, "can't start the recording service: ${it.message}") }
        }

        /** [next] is when the recording begins, 0 for none. */
        private fun setAlarm(context: Context, next: Long) {
            if (next == alarm)
                return
            alarm = next
            val manager = context.getSystemService(AlarmManager::class.java)
            val intent = PendingIntent.getForegroundService(context, 0, Intent(context, RecordingService::class.java),
                PendingIntent.FLAG_IMMUTABLE)
            when {
                next == 0L -> manager.cancel(intent)
                onTime(context) -> manager.setExactAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, next - EARLY, intent)
                else -> manager.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, next - EARLY, intent)
            }
        }

        /** After a restart of the device or an update of the app, which both clear the alarm. */
        fun restore(context: Context) {
            val due = settings(context).getLong(DUE, 0)
            alarm = 0
            if (due == 0L)
                return
            if (due - EARLY <= System.currentTimeMillis()) start(context) else setAlarm(context, due)
        }

        private fun settings(context: Context) = context.getSharedPreferences("qsatip", MODE_PRIVATE)

        /** Whether Android lets the app start for planned recordings. The user can allow it. */
        fun onTime(context: Context) = Build.VERSION.SDK_INT < 31 ||
            context.getSystemService(AlarmManager::class.java).canScheduleExactAlarms()

        /** Opens Android's page for it; false when the device has none. */
        fun askOnTime(context: Context): Boolean = Build.VERSION.SDK_INT >= 31 && runCatching {
            context.startActivity(Intent(Settings.ACTION_REQUEST_SCHEDULE_EXACT_ALARM,
                Uri.fromParts("package", context.packageName, null)))
        }.isSuccess
    }

    private var multicast: WifiManager.MulticastLock? = null
    private var wifiLock: WifiManager.WifiLock? = null
    private var wakeLock: PowerManager.WakeLock? = null
    private var shown = Shown()

    private data class Shown(
        val titles: List<String> = emptyList(),
        val copying: String = "",
        val work: Work? = null,
    )

    override fun onCreate() {
        super.onCreate()
        instance = this
        // Without a sound, but not of low importance: many phones hide those on the lock screen.
        val channel = NotificationChannel(CHANNEL, tr(R.string.recordings_guide_and_search), NotificationManager.IMPORTANCE_DEFAULT)
        channel.setSound(null, null)
        channel.enableVibration(false)
        channel.lockscreenVisibility = Notification.VISIBILITY_PUBLIC
        getSystemService(NotificationManager::class.java).apply {
            // Its name up to 1.0.
            deleteNotificationChannel("recording")
            createNotificationChannel(channel)
        }
        val wifi = applicationContext.getSystemService(WifiManager::class.java)
        multicast = wifi.createMulticastLock("qsatip:recording").apply {
            setReferenceCounted(false)
            acquire()
        }
        // The low latency mode only works while the app is on the screen.
        @Suppress("DEPRECATION")
        wifiLock = wifi.createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF, "qsatip:recording").apply {
            setReferenceCounted(false)
            acquire()
        }
        wakeLock = getSystemService(PowerManager::class.java)
            .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "qsatip:recording").apply {
                setReferenceCounted(false)
                acquire()
            }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        // Android wants the notification soon after the start, whatever else happens.
        shown = shown.copy(work = work)
        val visible = runCatching {
            val notification = notification()
            if (Build.VERSION.SDK_INT >= 29)
                startForeground(NOTIFICATION, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)
            else
                startForeground(NOTIFICATION, notification)
        }
        if (visible.isFailure) {
            Log.w(TAG, "no recording in the background: ${visible.exceptionOrNull()?.message}")
            stopSelf()
            return START_NOT_STICKY
        }
        Core.start(this)
        if (intent?.action == ACTION_STOP) {
            reader.execute {
                Core.recordings().filter { it.state == "recording" }.forEach { Core.stopRecording(it.id) }
            }
        }
        if (intent?.action == ACTION_STOP_WORK)
            reader.execute {
                Core.cancelGuideUpdate()
                Core.cancelScan()
            }
        // Ends it again when there is nothing to do.
        update(applicationContext)
        return START_STICKY
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onDestroy() {
        instance = null
        stayAwake(false)
        stopForeground(STOP_FOREGROUND_REMOVE)
        super.onDestroy()
    }

    /** Not needed while a finished search waits to be saved. */
    private fun stayAwake(on: Boolean) {
        if (on) {
            multicast?.acquire()
            wifiLock?.acquire()
            wakeLock?.acquire()
        } else {
            multicast?.release()
            wifiLock?.release()
            wakeLock?.release()
        }
    }

    private fun show(titles: List<String>, copying: Export.Job?) {
        val now = Shown(titles, copying?.title.orEmpty(), work)
        if (now == shown)
            return
        shown = now
        stayAwake(titles.isNotEmpty() || copying != null || work?.running != false)
        getSystemService(NotificationManager::class.java).notify(NOTIFICATION, notification())
    }

    private fun notification(): Notification {
        val (titles, copying) = shown
        val work = shown.work.takeIf { titles.isEmpty() && copying.isEmpty() }
        val builder = Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle(when {
                titles.isNotEmpty() -> tr(R.string.recording)
                copying.isNotEmpty() -> tr(R.string.copying)
                work != null -> work.title
                else -> tr(R.string.a_recording_is_about_to_start)
            })
            .setContentText(work?.text ?: titles.joinToString().ifEmpty { copying })
            .setContentIntent(PendingIntent.getActivity(this, 0,
                Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
                PendingIntent.FLAG_IMMUTABLE))
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setVisibility(Notification.VISIBILITY_PUBLIC)
        if (work?.running == true) {
            builder.setProgress(100, work.percent, false)
            if (Build.VERSION.SDK_INT >= 36) {
                // Android may show it in the status bar too.
                builder.setStyle(Notification.ProgressStyle().setProgress(work.percent))
                    .setShortCriticalText("${work.percent} %")
                    .addExtras(Bundle().apply { putBoolean("android.requestPromotedOngoing", true) })
            }
        }
        if (titles.isNotEmpty() || work?.running == true) {
            val action = if (work != null) ACTION_STOP_WORK else ACTION_STOP
            val stop = PendingIntent.getService(this, 0,
                Intent(this, RecordingService::class.java).setAction(action), PendingIntent.FLAG_IMMUTABLE)
            builder.addAction(Notification.Action.Builder(
                Icon.createWithResource(this, android.R.drawable.ic_menu_close_clear_cancel), tr(R.string.stop), stop).build())
        }
        return builder.build()
    }
}

/** Sets the alarm for planned recordings again when Android has dropped it. */
class RecordingReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) = RecordingService.restore(context.applicationContext)
}
