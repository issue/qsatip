// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.RemoteAction
import android.app.Service
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.ServiceInfo
import android.graphics.drawable.Icon
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.media.MediaMetadata
import android.media.session.MediaSession
import android.media.session.PlaybackState
import android.net.wifi.WifiManager
import android.os.Build
import android.os.IBinder
import android.os.PowerManager

/**
 * Runs while something plays, so that the sound goes on with the screen off or in another app.
 * Shows the controls in a notification and on the lock screen, gives way to calls and other
 * sound, and keeps Wi-Fi and the CPU awake for the stream.
 */
class PlaybackService : Service() {
    /** What the notification shows. */
    data class Info(val title: String, val subtitle: String, val paused: Boolean)

    /** The activity's player, driven from the notification, the lock screen and audio focus. */
    interface Controls {
        fun setPaused(paused: Boolean)
        fun stop()
    }

    companion object {
        var controls: Controls? = null
        private var info: Info? = null
        private var instance: PlaybackService? = null

        private const val CHANNEL = "playback"
        private const val NOTIFICATION = 1
        private const val ACTION_PLAY = "io.github.issue.qsatip.PLAY"
        private const val ACTION_PAUSE = "io.github.issue.qsatip.PAUSE"
        private const val ACTION_STOP = "io.github.issue.qsatip.STOP"

        /** Shows what plays, starting the service; null stops it. */
        fun update(context: Context, now: Info?) {
            if (now == info)
                return
            info = now
            val running = instance
            when {
                now == null -> running?.stopSelf()
                running == null -> context.startForegroundService(Intent(context, PlaybackService::class.java))
                else -> running.refresh()
            }
        }

        /** Play or pause, for the picture-in-picture window. */
        fun toggleAction(context: Context, paused: Boolean): RemoteAction {
            val icon = Icon.createWithResource(context,
                if (paused) android.R.drawable.ic_media_play else android.R.drawable.ic_media_pause)
            val title = if (paused) tr(R.string.play) else tr(R.string.pause)
            return RemoteAction(icon, title, title, intent(context, if (paused) ACTION_PLAY else ACTION_PAUSE))
        }

        private fun intent(context: Context, action: String): PendingIntent =
            PendingIntent.getService(context, action.hashCode(),
                Intent(context, PlaybackService::class.java).setAction(action), PendingIntent.FLAG_IMMUTABLE)
    }

    private lateinit var session: MediaSession
    private lateinit var audio: AudioManager
    private lateinit var focus: AudioFocusRequest
    private var wifiLock: WifiManager.WifiLock? = null
    private var wakeLock: PowerManager.WakeLock? = null
    // Paused for a call or the like, to play on when it ends.
    private var pausedForFocus = false
    private var hasFocus = false
    private var started = false

    private val noisy = object : BroadcastReceiver() {
        // Headphones out: the phone's speaker shouldn't take over.
        override fun onReceive(context: Context, intent: Intent) {
            controls?.setPaused(true)
        }
    }

    override fun onCreate() {
        super.onCreate()
        instance = this
        val manager = getSystemService(NotificationManager::class.java)
        manager.createNotificationChannel(
            NotificationChannel(CHANNEL, tr(R.string.playback), NotificationManager.IMPORTANCE_LOW))

        session = MediaSession(this, "qsatip").apply {
            setCallback(object : MediaSession.Callback() {
                override fun onPlay() { controls?.setPaused(false) }
                override fun onPause() { controls?.setPaused(true) }
                override fun onStop() { controls?.stop() }
            })
            setSessionActivity(openApp())
            isActive = true
        }

        audio = getSystemService(AudioManager::class.java)
        focus = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setAudioAttributes(AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_MEDIA)
                .setContentType(AudioAttributes.CONTENT_TYPE_MOVIE)
                .build())
            .setOnAudioFocusChangeListener(::focusChanged)
            .build()
        hasFocus = audio.requestAudioFocus(focus) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
        val filter = IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY)
        if (Build.VERSION.SDK_INT >= 33)
            registerReceiver(noisy, filter, RECEIVER_NOT_EXPORTED)
        else
            registerReceiver(noisy, filter)

        val wifi = applicationContext.getSystemService(WifiManager::class.java)
        val mode = if (Build.VERSION.SDK_INT >= 29) WifiManager.WIFI_MODE_FULL_LOW_LATENCY
            else @Suppress("DEPRECATION") WifiManager.WIFI_MODE_FULL_HIGH_PERF
        wifiLock = wifi.createWifiLock(mode, "qsatip:playback").apply {
            setReferenceCounted(false)
            acquire()
        }
        wakeLock = getSystemService(PowerManager::class.java)
            .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "qsatip:playback").apply {
                setReferenceCounted(false)
                acquire()
            }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        // Android wants the notification soon after the start, whatever else happens.
        if (!started) {
            started = true
            val notification = notification(info ?: Info("", "", false))
            if (Build.VERSION.SDK_INT >= 29)
                startForeground(NOTIFICATION, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK)
            else
                startForeground(NOTIFICATION, notification)
        }
        when (intent?.action) {
            ACTION_PLAY -> controls?.setPaused(false)
            ACTION_PAUSE -> controls?.setPaused(true)
            ACTION_STOP -> controls?.stop()
        }
        if (info == null)
            stopSelf()
        else
            refresh()
        return START_NOT_STICKY
    }

    override fun onBind(intent: Intent?): IBinder? = null

    // Swiped away from the recent apps: playback ends with it.
    override fun onTaskRemoved(rootIntent: Intent?) {
        controls?.stop()
        stopSelf()
    }

    override fun onDestroy() {
        instance = null
        unregisterReceiver(noisy)
        audio.abandonAudioFocusRequest(focus)
        session.isActive = false
        session.release()
        wifiLock?.release()
        wakeLock?.release()
        stopForeground(STOP_FOREGROUND_REMOVE)
        super.onDestroy()
    }

    private fun refresh() {
        val now = info ?: return
        // Played again after another app took the sound.
        if (!now.paused && !hasFocus)
            hasFocus = audio.requestAudioFocus(focus) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
        session.setMetadata(MediaMetadata.Builder()
            .putString(MediaMetadata.METADATA_KEY_TITLE, now.title)
            .putString(MediaMetadata.METADATA_KEY_ARTIST, now.subtitle)
            .build())
        session.setPlaybackState(PlaybackState.Builder()
            .setState(if (now.paused) PlaybackState.STATE_PAUSED else PlaybackState.STATE_PLAYING,
                PlaybackState.PLAYBACK_POSITION_UNKNOWN, 1f)
            .setActions(PlaybackState.ACTION_PLAY or PlaybackState.ACTION_PAUSE or
                PlaybackState.ACTION_PLAY_PAUSE or PlaybackState.ACTION_STOP)
            .build())
        getSystemService(NotificationManager::class.java).notify(NOTIFICATION, notification(now))
    }

    private fun notification(now: Info): Notification {
        val toggle = if (now.paused)
            action(android.R.drawable.ic_media_play, tr(R.string.play), ACTION_PLAY)
        else
            action(android.R.drawable.ic_media_pause, tr(R.string.pause), ACTION_PAUSE)
        return Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle(now.title)
            .setContentText(now.subtitle)
            .setContentIntent(openApp())
            .setOngoing(true)
            .setVisibility(Notification.VISIBILITY_PUBLIC)
            .addAction(toggle)
            .addAction(action(android.R.drawable.ic_menu_close_clear_cancel, tr(R.string.stop), ACTION_STOP))
            .setStyle(Notification.MediaStyle()
                .setMediaSession(session.sessionToken)
                .setShowActionsInCompactView(0, 1))
            .build()
    }

    private fun action(icon: Int, title: String, action: String) =
        Notification.Action.Builder(Icon.createWithResource(this, icon), title, intent(this, action)).build()

    private fun openApp(): PendingIntent =
        PendingIntent.getActivity(this, 0,
            Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
            PendingIntent.FLAG_IMMUTABLE)

    private fun focusChanged(change: Int) {
        when (change) {
            AudioManager.AUDIOFOCUS_LOSS -> {
                hasFocus = false
                pausedForFocus = false
                controls?.setPaused(true)
            }
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT -> if (info?.paused == false) {
                pausedForFocus = true
                controls?.setPaused(true)
            }
            AudioManager.AUDIOFOCUS_GAIN -> if (pausedForFocus) {
                pausedForFocus = false
                controls?.setPaused(false)
            }
        }
    }
}
