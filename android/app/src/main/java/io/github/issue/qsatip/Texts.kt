// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import android.app.Application
import android.content.res.Configuration
import androidx.annotation.StringRes
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.setValue

class QSatIPApplication : Application() {
    override fun onCreate() {
        super.onCreate()
        application = this
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        configuration++
    }
}

private lateinit var application: Application
private var configuration by mutableIntStateOf(0)

/** A text in the user's language, also outside of Compose. */
internal fun tr(@StringRes id: Int, vararg args: Any?): String {
    // Read so that the screens change with the language.
    configuration
    return application.getString(id, *args)
}
