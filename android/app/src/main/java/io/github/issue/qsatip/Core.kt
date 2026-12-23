// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.app.Activity
import android.os.Build
import android.os.Handler
import android.os.Looper

/** The app core in C++ (libsatip, Qt). Qt runs on a thread of its own. */
object Core {
    const val SERVERS_CHANGED = 1
    const val CHANNELS_CHANGED = 2
    const val STATUS_CHANGED = 4

    private val main = Handler(Looper.getMainLooper())
    private var listener: ((Int) -> Unit)? = null

    fun start(activity: Activity, onChange: (Int) -> Unit) {
        listener = onChange
        // Qt's Java side holds the activity, as when Qt starts an app itself.
        // Qt Core reads it when it loads, so this comes first. The methods
        // are package-private.
        val qtNative = Class.forName("org.qtproject.qt.android.QtNative")
        qtNative.getDeclaredMethod("setClassLoader", ClassLoader::class.java)
            .apply { isAccessible = true }.invoke(null, javaClass.classLoader)
        qtNative.getDeclaredMethod("setActivity", Activity::class.java)
            .apply { isAccessible = true }.invoke(null, activity)
        // Android calls JNI_OnLoad only for libraries loaded here, and Qt's
        // needs it, so Qt goes first, in the order it depends on.
        val abi = Build.SUPPORTED_ABIS.first { it == "arm64-v8a" || it == "x86_64" }
        System.loadLibrary("c++_shared")
        for (name in listOf("Qt6Core", "Qt6Network", "Qt6Sql", "qsatip_jni")) {
            System.loadLibrary("${name}_$abi")
        }
        // Qt's plugins are files in the app's library folder.
        nativeStart(activity.applicationInfo.nativeLibraryDir)
    }

    // From Qt's thread.
    @JvmStatic
    fun onChanged(what: Int) {
        main.post { listener?.invoke(what) }
    }

    @JvmStatic private external fun nativeStart(pluginDir: String)
    @JvmStatic external fun nativeServers(): Array<String>
    @JvmStatic external fun nativeSelectServer(row: Int)
    @JvmStatic external fun nativeAddServer(address: String)
    @JvmStatic external fun nativeChannels(): Array<String>
    @JvmStatic external fun nativeStatus(): String
    @JvmStatic external fun nativeLog(): String
}
