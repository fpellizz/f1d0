package io.github.fpellizz.f1d0.data.http

import io.github.fpellizz.f1d0.core.model.F1d0Error
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import okhttp3.Call
import okhttp3.Callback
import okhttp3.FormBody
import okhttp3.Interceptor
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody
import okhttp3.Response
import okio.BufferedSink
import okio.source
import java.io.IOException
import java.io.InputStream
import java.net.Inet4Address
import java.net.InetAddress
import java.util.concurrent.TimeUnit
import kotlin.coroutines.resumeWithException

/** Where to reach one board: candidate base hosts in order of preference, plus the app token. */
data class HttpTarget(val hosts: List<String>, val appToken: String?) {
    override fun toString() = "HttpTarget(hosts=$hosts, token=${if (appToken == null) "none" else "***"})"
}

/** The board answered, [host] is the one that worked (remembered by the caller). */
data class HttpReply(val host: String, val body: String)

/**
 * Plain-HTTP client of the board API (`firmware/main/web.c`).
 *
 * - every request carries `X-F1d0-App: <token>` when the pet has one; POSTs carry `X-F1d0: 1`;
 * - hosts are tried in order until one connects (mDNS IP, last IP, `<host>.local`);
 * - HTTP status codes become [F1d0Error]s ([mapError]);
 * - redirects are not followed: unknown URLs on the board redirect to the setup page, which
 *   means "this firmware does not have that endpoint" ([F1d0Error.Unsupported]).
 */
class BoardHttp(base: OkHttpClient) {

    private val client: OkHttpClient = base.newBuilder()
        .followRedirects(false)
        .followSslRedirects(false)
        .retryOnConnectionFailure(true)
        .connectTimeout(4, TimeUnit.SECONDS)
        .readTimeout(8, TimeUnit.SECONDS)
        .writeTimeout(8, TimeUnit.SECONDS)
        .addInterceptor(LanOnlyInterceptor)
        .build()

    suspend fun get(target: HttpTarget, path: String, timeoutSeconds: Long = 8): HttpReply =
        exchange(target, timeoutSeconds) { host -> Request.Builder().url(url(host, path)).get() }

    suspend fun post(target: HttpTarget, path: String, form: Map<String, String?>, timeoutSeconds: Long = 8): HttpReply =
        exchange(target, timeoutSeconds) { host ->
            val body = FormBody.Builder().apply { form.forEach { (k, v) -> if (v != null) add(k, v) } }.build()
            Request.Builder().url(url(host, path)).post(body).header("X-F1d0", "1")
        }

    /** Raw upload (OTA), no write timeout; [onProgress] gets 0f..1f. Single host (no retry: the body is a stream). */
    suspend fun upload(
        target: HttpTarget,
        path: String,
        size: Long,
        open: () -> InputStream,
        onProgress: (Float) -> Unit,
    ): HttpReply {
        val body = object : RequestBody() {
            override fun contentType() = "application/octet-stream".toMediaType()
            override fun contentLength() = size
            override fun writeTo(sink: BufferedSink) {
                open().use { input ->
                    val src = input.source()
                    var sent = 0L
                    while (true) {
                        val n = src.read(sink.buffer, 8192)
                        if (n < 0) break
                        sink.emit()
                        sent += n
                        onProgress((sent.toFloat() / size).coerceIn(0f, 1f))
                    }
                }
            }
        }
        val c = client.newBuilder().writeTimeout(0, TimeUnit.SECONDS).readTimeout(120, TimeUnit.SECONDS).build()
        val host = target.hosts.firstOrNull() ?: throw F1d0Error.Unreachable()
        val req = Request.Builder().url(url(host, path)).post(body).header("X-F1d0", "1").withToken(target).build()
        return HttpReply(host, execute(c, req))
    }

    private suspend fun exchange(target: HttpTarget, timeoutSeconds: Long, build: (String) -> Request.Builder): HttpReply {
        if (target.hosts.isEmpty()) throw F1d0Error.Unreachable()
        val c = if (timeoutSeconds == 8L) client else client.newBuilder().readTimeout(timeoutSeconds, TimeUnit.SECONDS).build()
        var last: Throwable? = null
        for (host in target.hosts.distinct()) {
            try {
                return HttpReply(host, execute(c, build(host).withToken(target).build()))
            } catch (e: F1d0Error.Unreachable) {
                last = e // try the next host
            }
        }
        throw F1d0Error.Unreachable(last)
    }

    private fun Request.Builder.withToken(t: HttpTarget) = apply { t.appToken?.let { header("X-F1d0-App", it) } }

    private suspend fun execute(c: OkHttpClient, req: Request): String = withContext(Dispatchers.IO) {
        val resp = try {
            c.newCall(req).await()
        } catch (e: IOException) {
            throw F1d0Error.Unreachable(e)
        }
        resp.use { r ->
            val text = try { r.body.string() } catch (e: IOException) { throw F1d0Error.Unreachable(e) }
            if (r.code in 200..299) text else throw mapError(r.code, text)
        }
    }

    companion object {
        fun url(host: String, path: String): String {
            val h = if (':' in host && !host.startsWith('[')) "[$host]" else host
            return "http://$h$path"
        }

        /** Board error (plain-text Italian body from `httpd_resp_send_err`) → domain error. */
        fun mapError(code: Int, body: String): F1d0Error {
            val msg = body.trim().take(200)
            return when {
                code in 300..399 -> F1d0Error.Unsupported("endpoint")
                code == 403 -> F1d0Error.NotAuthorized(msg)
                msg == "dorme" -> F1d0Error.Asleep()
                msg.startsWith("aggiornamento già in corso") || msg.startsWith("aggiornamento annullato da poco") ->
                    F1d0Error.Busy(msg)
                else -> F1d0Error.Rejected(code, msg)
            }
        }
    }
}

/** Cleartext only towards the LAN (architettura-android.md §3.3): `.local`, private and link-local IPs. */
object LanOnlyInterceptor : Interceptor {
    override fun intercept(chain: Interceptor.Chain): Response {
        val url = chain.request().url
        if (!url.isHttps && !isLanHost(url.host)) throw IOException("cleartext to a public host refused: ${url.host}")
        return chain.proceed(chain.request())
    }

    fun isLanHost(host: String): Boolean {
        val h = host.lowercase().trimEnd('.')
        if (h.endsWith(".local") || h == "localhost") return true
        if (!IPV4.matches(h) && ':' !in h) return false
        val addr = runCatching { InetAddress.getByName(h) }.getOrNull() ?: return false // literal: no DNS lookup
        if (addr is Inet4Address) {
            val b = addr.address.map { it.toInt() and 0xFF }
            if (b[0] == 100 && b[1] in 64..127) return true // CGNAT (some hotspots)
        }
        return addr.isSiteLocalAddress || addr.isLinkLocalAddress || addr.isLoopbackAddress ||
            (addr is java.net.Inet6Address && (addr.address[0].toInt() and 0xFE) == 0xFC) // ULA fc00::/7
    }

    private val IPV4 = Regex("""^\d{1,3}(\.\d{1,3}){3}$""")
}

internal suspend fun Call.await(): Response = suspendCancellableCoroutine { cont ->
    cont.invokeOnCancellation { runCatching { cancel() } }
    enqueue(object : Callback {
        override fun onFailure(call: Call, e: IOException) {
            if (cont.isActive) cont.resumeWithException(e)
        }

        override fun onResponse(call: Call, response: Response) {
            cont.resume(response) { _, r, _ -> r.close() }
        }
    })
}
