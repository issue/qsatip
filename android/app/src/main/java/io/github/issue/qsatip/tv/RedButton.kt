// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip.tv

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Color
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.KeyEvent
import android.webkit.CookieManager
import android.webkit.JavascriptInterface
import android.webkit.RenderProcessGoneDetail
import android.webkit.WebResourceError
import android.webkit.WebResourceRequest
import android.webkit.WebResourceResponse
import android.webkit.WebSettings
import android.webkit.WebStorage
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.viewinterop.AndroidView
import io.github.issue.qsatip.Core
import io.github.issue.qsatip.TvPlayer
import io.github.issue.qsatip.TvState
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import org.json.JSONObject
import java.io.ByteArrayInputStream
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URL

private const val TAG = "qsatip.hbbtv"
private val whole = Rect(0f, 0f, 1f, 1f)

/** The channel's HbbTV pages in Android's browser. Used on the main thread. */
class RedButton(private val tv: TvState, private val player: TvPlayer, private val onClose: (failed: Boolean) -> Unit) {
    private val main = Handler(Looper.getMainLooper())
    private var config by mutableStateOf<JSONObject?>(null)
    val open get() = config != null

    /** Where the page wants the live picture, as fractions; empty for none. */
    var picture by mutableStateOf(whole)
        private set
    /** A video of the page plays; live TV is off, as many TVs decode only one at a time. */
    var playing by mutableStateOf(false)
        private set
    private val resume = Runnable { resumeLive() }
    private var view: WebView? = null
    private var pressed = false

    /** Waits for the pages of the channel. Not on this thread, as the core may be busy. */
    suspend fun load() {
        val known = withTimeoutOrNull(15000) {
            withContext(Dispatchers.IO) { Core.requestApplications() }
            var text = ""
            while (text.isEmpty()) {
                delay(200)
                text = withContext(Dispatchers.IO) { Core.applications() }
            }
            JSONObject(text)
        }
        if (known == null || known.optString("start").isEmpty()) close(failed = true) else config = known.put("volume", 1)
    }

    fun close(failed: Boolean = false) = onClose(failed)

    /** [onDone] gets whether the page had a use for the key. */
    fun press(key: Int, onDone: ((Boolean) -> Unit)? = null) {
        pressed = true
        val v = view
        if (v == null)
            onDone?.invoke(false)
        else
            v.evaluateJavascript("!!(window.__qsatip && window.__qsatip.press($key))") { onDone?.invoke(it == "true") }
    }

    @SuppressLint("SetJavaScriptEnabled")
    fun createView(context: Context): WebView {
        val config = config ?: JSONObject()
        if (!cleared) {
            // What the pages keep lasts until the app ends.
            cleared = true
            CookieManager.getInstance().removeAllCookies(null)
            WebStorage.getInstance().deleteAllData()
        }
        val script = context.assets.open("hbbtv.js").bufferedReader().use { it.readText() }
            .replace("@CONFIG@", config.toString().replace("<", "\\u003c"))
        return WebView(context).apply {
            setBackgroundColor(Color.TRANSPARENT)
            // The keys come from the app.
            isFocusable = false
            isVerticalScrollBarEnabled = false
            isHorizontalScrollBarEnabled = false
            settings.apply {
                javaScriptEnabled = true
                domStorageEnabled = true
                mediaPlaybackRequiresUserGesture = false
                useWideViewPort = true
                loadWithOverviewMode = true
                allowFileAccess = false
                allowContentAccess = false
                mixedContentMode = WebSettings.MIXED_CONTENT_ALWAYS_ALLOW
                userAgentString += " HbbTV/1.5.1 (;QSatIP;;;;)"
            }
            addJavascriptInterface(Host(), "qsatipHost")
            webViewClient = Client(script)
            view = this
            pressed = false
            Log.i(TAG, "open ${config.optString("start")}")
            loadUrl(config.optString("start"))
        }
    }

    fun release(v: WebView) {
        main.removeCallbacksAndMessages(null)
        v.destroy()
        view = null
        config = null
        picture = whole
        player.mute(false)
        resumeLive()
    }

    private fun videoPlays(on: Boolean) {
        main.removeCallbacks(resume)
        if (on) {
            player.mute(true)
            if (!playing) {
                playing = true
                tv.suspendLive()
            }
        } else if (playing) {
            // Not between two videos.
            main.postDelayed(resume, 1500)
        }
    }

    private fun resumeLive() {
        if (!playing)
            return
        playing = false
        player.mute(false)
        tv.resumeLive()
    }

    private inner class Host {
        // From the browser's thread.
        @JavascriptInterface
        fun postMessage(text: String) {
            main.post { if (view != null) handle(JSONObject(text)) }
        }
    }

    private fun handle(o: JSONObject) {
        when (o.optString("type")) {
            "picture" -> {
                val r = o.getJSONArray("rect")
                val left = r.getDouble(0).toFloat()
                val top = r.getDouble(1).toFloat()
                picture = Rect(left, top, left + r.getDouble(2).toFloat(), top + r.getDouble(3).toFloat()).intersect(whole)
                videoPlays(o.getBoolean("playing"))
            }
            // The start page waits for the red key, which the user has already pressed.
            "loaded" -> if (!pressed) main.postDelayed({ if (!pressed) press(RED) }, 1500)
            "dash" -> view?.let { v ->
                val dash = v.context.assets.open("dash.mediaplayer.min.js").bufferedReader().use { it.readText() }
                v.evaluateJavascript("$dash\n;window.__qsatip.dashReady();", null)
            }
            "close" -> close()
            "log" -> Log.d(TAG, o.optString("text"))
        }
    }

    private fun fail(why: String) {
        Log.w(TAG, why)
        main.post { if (view != null) close(failed = true) }
    }

    /** WebView doesn't show the TV page types, so the pages are read here and handed over as XHTML. */
    private inner class Client(private val script: String) : WebViewClient() {
        override fun shouldInterceptRequest(view: WebView, request: WebResourceRequest): WebResourceResponse? {
            if (!request.isForMainFrame || request.method != "GET" || request.url.scheme !in listOf("http", "https"))
                return null
            return try {
                read(request)
            } catch (e: IOException) {
                fail("${request.url.host}: $e")
                WebResourceResponse("text/plain", "utf-8", ByteArrayInputStream(ByteArray(0)))
            }
        }

        private fun read(request: WebResourceRequest): WebResourceResponse {
            val address = request.url.toString()
            val cookies = CookieManager.getInstance()
            val c = URL(address).openConnection() as HttpURLConnection
            try {
                c.instanceFollowRedirects = false
                c.connectTimeout = 10000
                c.readTimeout = 15000
                request.requestHeaders.filterKeys { !it.equals("Accept-Encoding", true) }.forEach { (k, v) -> c.setRequestProperty(k, v) }
                cookies.getCookie(address)?.let { c.setRequestProperty("Cookie", it) }
                val status = c.responseCode
                c.headerFields.filterKeys { it.equals("Set-Cookie", true) }.values.flatten().forEach { cookies.setCookie(address, it) }
                val to = c.getHeaderField("Location")
                if (status in 300..399 && to != null) {
                    // A page can't be answered with a redirect here.
                    val target = JSONObject.quote(URL(URL(address), to).toString()).replace("<", "\\u003c")
                    return page("text/html", "utf-8", "<script>location.replace($target)</script>".toByteArray())
                }
                if (status >= 400)
                    throw IOException("HTTP $status")
                val type = (c.contentType ?: "text/html").substringBefore(';').trim().lowercase()
                val charset = Regex("charset=\"?([\\w-]+)", RegexOption.IGNORE_CASE).find(c.contentType ?: "")?.groupValues?.get(1) ?: "utf-8"
                val body = c.inputStream.use { it.readBytes() }
                return when (type) {
                    "application/vnd.hbbtv.xhtml+xml", "application/ce-html+xml", "application/xhtml+xml" ->
                        page("application/xhtml+xml", charset, withScript(body))
                    "text/html" -> page(type, charset, withScript(body))
                    else -> page(type, charset, body)
                }
            } finally {
                c.disconnect()
            }
        }

        private fun page(type: String, charset: String, body: ByteArray) = WebResourceResponse(type, charset, ByteArrayInputStream(body))

        /** The script first in the head, in ASCII so that it fits any encoding. */
        private fun withScript(body: ByteArray): ByteArray {
            // The page's own viewport would make it too big for the screen.
            val text = body.toString(Charsets.ISO_8859_1).replace(viewport, "")
            val safe = buildString { script.forEach { if (it.code < 128) append(it) else append("\\u%04x".format(it.code)) } }
            val added = "<meta name=\"viewport\" content=\"width=1280\"/><script type=\"text/javascript\">//<![CDATA[\n$safe\n//]]></script>"
            val head = Regex("<head[^>]*>", RegexOption.IGNORE_CASE).find(text) ?: return body
            return text.replaceRange(head.range.last + 1, head.range.last + 1, added).toByteArray(Charsets.ISO_8859_1)
        }

        override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest) =
            request.url.scheme !in listOf("http", "https")

        override fun onReceivedError(view: WebView, request: WebResourceRequest, error: WebResourceError) {
            if (request.isForMainFrame)
                fail("${request.url.host}: ${error.description}")
        }

        // Without this, the app would end with the browser.
        override fun onRenderProcessGone(view: WebView, detail: RenderProcessGoneDetail): Boolean {
            fail("browser ended")
            return true
        }
    }

    companion object {
        private var cleared = false
        private val viewport = Regex("<meta[^>]*name=[\"']viewport[\"'][^>]*>", RegexOption.IGNORE_CASE)

        // As the pages know them (CEA-2014).
        const val ENTER = 13
        const val RED = 403
        const val BACK = 461
        val keys = mapOf(
            KeyEvent.KEYCODE_DPAD_LEFT to 37, KeyEvent.KEYCODE_DPAD_UP to 38, KeyEvent.KEYCODE_DPAD_RIGHT to 39,
            KeyEvent.KEYCODE_DPAD_DOWN to 40, KeyEvent.KEYCODE_PROG_RED to RED, KeyEvent.KEYCODE_PROG_GREEN to 404,
            KeyEvent.KEYCODE_PROG_YELLOW to 405, KeyEvent.KEYCODE_PROG_BLUE to 406, KeyEvent.KEYCODE_MEDIA_REWIND to 412,
            KeyEvent.KEYCODE_MEDIA_STOP to 413, KeyEvent.KEYCODE_MEDIA_PLAY to 415, KeyEvent.KEYCODE_MEDIA_PAUSE to 19,
            KeyEvent.KEYCODE_MEDIA_FAST_FORWARD to 417, KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE to 463,
        ) + (0..9).flatMap { listOf(KeyEvent.KEYCODE_0 + it to 48 + it, KeyEvent.KEYCODE_NUMPAD_0 + it to 48 + it) }
    }
}

/** The page over the picture. It closes with this. */
@Composable
internal fun PageView(red: RedButton, modifier: Modifier = Modifier) =
    AndroidView({ red.createView(it) }, modifier.fillMaxSize().aspectRatio(16f / 9), onRelease = { red.release(it) })

/** Puts the live picture where the page wants it. */
@Composable
internal fun PagePlace(place: Rect, content: @Composable BoxScope.() -> Unit) {
    BoxWithConstraints(Modifier.fillMaxSize()) {
        val shown = place.width > 0 && place.height > 0
        val r = if (shown) place else whole
        // Kept while hidden, as the player draws on it.
        Box(Modifier.offset(maxWidth * r.left, maxHeight * r.top).size(maxWidth * r.width, maxHeight * r.height)
            .alpha(if (shown) 1f else 0f), contentAlignment = Alignment.Center, content = content)
    }
}
