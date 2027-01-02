// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.Manifest
import android.app.PictureInPictureParams
import android.app.UiModeManager
import android.content.Context
import android.content.pm.PackageManager
import android.content.res.Configuration
import android.net.wifi.WifiManager
import android.os.Build
import android.os.Bundle
import android.util.Rational
import android.view.KeyEvent
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.annotation.RequiresApi
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.CalendarMonth
import androidx.compose.material.icons.filled.FiberManualRecord
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Tv
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.dynamicDarkColorScheme
import androidx.compose.material3.dynamicLightColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import io.github.issue.qsatip.tv.TvApp
import io.github.issue.qsatip.tv.TvUi
import kotlinx.coroutines.launch

class MainActivity : ComponentActivity() {
    private var multicast: WifiManager.MulticastLock? = null
    private lateinit var player: TvPlayer
    private lateinit var tv: TvState
    // On a TV: its own screens, for the remote.
    private var remote: TvUi? = null
    private var pictureInPicture by mutableStateOf(false)
    // Picture-in-picture is offered while a picture plays, not for radio.
    private var pictureInPictureAllowed = false
    private var pictureInPictureParams: PictureInPictureParams? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        // Discovery needs multicast, which Android filters out otherwise.
        val wifi = applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager
        multicast = wifi.createMulticastLock("qsatip-ssdp").apply {
            setReferenceCounted(false)
            acquire()
        }
        // Loads the native libraries, the player's too.
        Core.start(this)
        Core.setChangeListener { what -> tv.refresh(what) }
        player = TvPlayer(this)
        tv = TvState(player, getSharedPreferences("qsatip", MODE_PRIVATE), this)
        // For testing where discovery can't reach the servers, as in the emulator.
        intent.getStringExtra("server")?.let { Core.addServer(it) }
        val mode = (getSystemService(UI_MODE_SERVICE) as UiModeManager).currentModeType
        if (mode == Configuration.UI_MODE_TYPE_TELEVISION || intent.getBooleanExtra("tv", false))
            remote = TvUi(tv, player, getSharedPreferences("qsatip", MODE_PRIVATE), leave = { finish() })
        tv.refresh(Core.ALL_CHANGED)

        PlaybackService.controls = object : PlaybackService.Controls {
            override fun setPaused(paused: Boolean) {
                if (tv.playing != null)
                    tv.pause(paused)
            }
            override fun stop() = tv.closePlayer()
        }
        lifecycleScope.launch {
            snapshotFlow { playbackInfo() }.collect { PlaybackService.update(this@MainActivity, it) }
        }
        lifecycleScope.launch {
            snapshotFlow { Triple(showsPicture(), player.aspect, player.paused) }
                .collect { (picture, aspect, paused) -> updatePictureInPicture(picture, aspect, paused) }
        }

        if (remote == null && Build.VERSION.SDK_INT >= 33) {
            lifecycleScope.launch {
                snapshotFlow { tv.guideUpdate.running || tv.scan.running || tv.recordings.any { it.state == "recording" } }
                    .collect { if (it) askForNotifications() }
            }
        }

        remote?.let { ui ->
            setContent {
                TvApp(tv, player, ui)
                FullScreen(tv.playing != null)
            }
            return
        }
        setContent {
            val context = LocalContext.current
            val dark = isSystemInDarkTheme()
            val colors = when {
                android.os.Build.VERSION.SDK_INT >= 31 -> if (dark) dynamicDarkColorScheme(context) else dynamicLightColorScheme(context)
                dark -> darkColorScheme()
                else -> lightColorScheme()
            }
            MaterialTheme(colorScheme = colors) {
                App(tv, player)
            }
        }
    }

    /** When there is something to show in them. After two refusals Android doesn't ask any more. */
    @RequiresApi(33)
    private fun askForNotifications() {
        val permission = Manifest.permission.POST_NOTIFICATIONS
        if (checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED)
            requestPermissions(arrayOf(permission), 0)
    }

    override fun onStart() {
        super.onStart()
        player.showVideo(true)
        remote?.shown()
        Core.pauseFinder(false)
    }

    // The settings for both may have been open in between.
    override fun onResume() {
        super.onResume()
        Core.updateLocale()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        Core.updateLocale()
    }

    override fun dispatchKeyEvent(event: KeyEvent) =
        remote?.onKey(event) == true || super.dispatchKeyEvent(event)

    // In the background only the sound plays; on a TV nothing does.
    override fun onStop() {
        remote?.hidden()
        player.showVideo(false)
        Core.pauseFinder(true)
        super.onStop()
    }

    // Before Android 12 the small window has to be asked for on the way out.
    override fun onUserLeaveHint() {
        super.onUserLeaveHint()
        val params = pictureInPictureParams
        if (Build.VERSION.SDK_INT < 31 && pictureInPictureAllowed && params != null)
            runCatching { enterPictureInPictureMode(params) }
    }

    override fun onPictureInPictureModeChanged(inPictureInPicture: Boolean, newConfig: Configuration) {
        super.onPictureInPictureModeChanged(inPictureInPicture, newConfig)
        pictureInPicture = inPictureInPicture
        // Closed rather than opened full screen again: playback ends with the window.
        if (!inPictureInPicture && lifecycle.currentState == Lifecycle.State.CREATED)
            tv.closePlayer()
    }

    override fun onDestroy() {
        // Ends the server's session too, so the tuner is free at once. The player
        // goes with the activity, even when Android only creates it again.
        tv.closePlayer()
        tv.closeFinder()
        remote?.release()
        tv.release()
        PlaybackService.update(this, null)
        PlaybackService.controls = null
        player.release()
        multicast?.release()
        super.onDestroy()
    }

    @Composable
    private fun App(tv: TvState, player: TvPlayer) {
        var tab by rememberSaveable { mutableIntStateOf(0) }
        val target = tv.playing
        Box(Modifier.fillMaxSize()) {
            Scaffold(
                bottomBar = {
                    NavigationBar {
                        tabs.forEachIndexed { i, (label, icon) ->
                            NavigationBarItem(
                                selected = tab == i,
                                onClick = { tab = i },
                                icon = { Icon(icon, null) },
                                label = { Text(label) },
                            )
                        }
                    }
                },
            ) { padding ->
                // The screens' top bars take the status bar themselves.
                Box(Modifier.fillMaxSize().padding(bottom = padding.calculateBottomPadding())) {
                    when (tab) {
                        0 -> ChannelsScreen(tv)
                        1 -> GuideScreen(tv)
                        2 -> RecordingsScreen(tv)
                        else -> SettingsScreen(tv)
                    }
                }
            }
            if (tv.searching)
                ScanScreen(tv)
            if (tv.finderOpen)
                FinderScreen(tv)
            if (target != null) {
                BackHandler { tv.closePlayer() }
                PlayerScreen(tv, player, target, pictureInPicture)
            }
        }
        FullScreen(target != null)
    }

    private fun playbackInfo(): PlaybackService.Info? {
        val target = tv.playing ?: return null
        return PlaybackService.Info(playingTitle(tv, target), playingSubtitle(tv, target), player.paused)
    }

    private fun showsPicture(): Boolean {
        if (remote != null)
            return false
        val target = tv.playing ?: return false
        return !(target is PlayerTarget.Live && target.channel.radio)
    }

    private fun updatePictureInPicture(picture: Boolean, aspect: Float, paused: Boolean) {
        pictureInPictureAllowed = picture
        // Android takes shapes between 1:2.39 and 2.39:1.
        val shape = (if (aspect > 0) aspect else 16f / 9f).coerceIn(0.42f, 2.39f)
        val builder = PictureInPictureParams.Builder()
            .setAspectRatio(Rational((shape * 1000).toInt(), 1000))
            .setActions(listOf(PlaybackService.toggleAction(this, paused)))
        if (Build.VERSION.SDK_INT >= 31)
            builder.setAutoEnterEnabled(picture).setSeamlessResizeEnabled(true)
        val params = builder.build()
        pictureInPictureParams = params
        runCatching { setPictureInPictureParams(params) }
    }

    /** Hides the system bars and keeps the screen on while the player shows. */
    @Composable
    private fun FullScreen(on: Boolean) {
        LaunchedEffect(on) {
            val controller = WindowCompat.getInsetsController(window, window.decorView)
            if (on) {
                controller.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                controller.hide(WindowInsetsCompat.Type.systemBars())
                window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
            } else {
                controller.show(WindowInsetsCompat.Type.systemBars())
                window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
            }
        }
    }

    private val tabs get() = listOf(
        tr(R.string.channels) to Icons.Filled.Tv,
        tr(R.string.guide) to Icons.Filled.CalendarMonth,
        tr(R.string.recordings) to Icons.Filled.FiberManualRecord,
        tr(R.string.settings) to Icons.Filled.Settings,
    )
}
