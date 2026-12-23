// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.content.Context
import android.net.wifi.WifiManager
import android.os.Bundle
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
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
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat

class MainActivity : ComponentActivity() {
    private var multicast: WifiManager.MulticastLock? = null
    private lateinit var player: TvPlayer
    private lateinit var tv: TvState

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
        Core.start(this) { what -> tv.refresh(what) }
        player = TvPlayer(this)
        tv = TvState(player, getSharedPreferences("qsatip", MODE_PRIVATE))
        // For testing where discovery can't reach the servers, as in the emulator.
        intent.getStringExtra("server")?.let { Core.addServer(it) }
        tv.refresh(Core.ALL_CHANGED)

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

    override fun onDestroy() {
        // Ends the server's session too, so the tuner is free at once.
        if (isFinishing)
            tv.closePlayer()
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
            if (target != null) {
                BackHandler { tv.closePlayer() }
                PlayerScreen(tv, player, target)
            }
        }
        FullScreen(target != null)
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

    private val tabs = listOf(
        "Channels" to Icons.Filled.Tv,
        "Guide" to Icons.Filled.CalendarMonth,
        "Recordings" to Icons.Filled.FiberManualRecord,
        "Settings" to Icons.Filled.Settings,
    )
}
