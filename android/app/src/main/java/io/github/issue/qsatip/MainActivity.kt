// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.content.Context
import android.net.wifi.WifiManager
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.ListItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

class MainActivity : ComponentActivity() {
    private var servers by mutableStateOf(listOf<List<String>>())
    private var channels by mutableStateOf(listOf<List<String>>())
    private var status by mutableStateOf("")
    private var multicast: WifiManager.MulticastLock? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        val wifi = applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager
        multicast = wifi.createMulticastLock("qsatip-ssdp").apply {
            setReferenceCounted(false)
            acquire()
        }
        Core.start(this) { what -> refresh(what) }
        // For testing where discovery can't reach the servers, as in the emulator.
        intent.getStringExtra("server")?.let { Core.nativeAddServer(it) }
        refresh(Core.SERVERS_CHANGED or Core.CHANNELS_CHANGED or Core.STATUS_CHANGED)

        setContent {
            MaterialTheme(colorScheme = if (isSystemInDarkTheme()) darkColorScheme() else lightColorScheme()) {
                Scaffold { padding ->
                    Column(Modifier.fillMaxSize().padding(padding)) {
                        Text(status, Modifier.padding(16.dp), style = MaterialTheme.typography.bodyMedium)
                        LazyColumn {
                            items(servers.size) { row ->
                                val s = servers[row]
                                ListItem(
                                    headlineContent = { Text(s[0]) },
                                    supportingContent = { Text("${s[1]} · ${s[2]}") },
                                    modifier = Modifier.clickable { Core.nativeSelectServer(row) },
                                )
                            }
                            item { HorizontalDivider() }
                            items(channels) { c ->
                                ListItem(
                                    leadingContent = { Text(c[0]) },
                                    headlineContent = { Text(c[1]) },
                                )
                            }
                        }
                    }
                }
            }
        }
    }

    override fun onDestroy() {
        multicast?.release()
        super.onDestroy()
    }

    private fun refresh(what: Int) {
        if (what and Core.SERVERS_CHANGED != 0)
            servers = Core.nativeServers().map { it.split('\n') }
        if (what and Core.CHANNELS_CHANGED != 0)
            channels = Core.nativeChannels().map { it.split('\n') }
        if (what and Core.STATUS_CHANGED != 0)
            status = Core.nativeStatus()
    }
}
