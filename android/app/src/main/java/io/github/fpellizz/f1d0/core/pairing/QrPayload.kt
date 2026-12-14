package io.github.fpellizz.f1d0.core.pairing

import java.net.URI
import java.net.URLDecoder

/**
 * The three QR codes a F1d0 can show (ux.md §3.1, protocollo-ble.md §4.2).
 * Pure Kotlin (no android.net.Uri) so it is unit-testable on the JVM.
 */
sealed interface QrPayload {

    /** `f1d0://p?v=1&i=<pet_id>&a=<ble addr>&h=<host>&k=<secret>`: app pairing (new firmware). */
    data class AppPairing(
        val version: Int,
        /** 8 hex, lower case. */
        val petId: String,
        /** BLE identity address, 12 hex upper case without colons. */
        val bleAddress: String,
        /** mDNS host hint, may be null. */
        val host: String?,
        /** One-time secret, base64url (22 chars). Never log it. */
        val secret: String,
    ) : QrPayload {
        override fun toString() = "AppPairing(v=$version, id=$petId, a=$bleAddress, h=$host, k=***)"
    }

    /** `WIFI:T:WPA;S:F1d0-XXXX;P:…;;`: setup access point of a new board. */
    data class SetupWifi(val ssid: String, val password: String?) : QrPayload {
        override fun toString() = "SetupWifi(ssid=$ssid, password=${if (password == null) "none" else "***"})"
    }

    /** `http://<host or ip>/`: page of a board already on the home Wi-Fi (HTTP-only pairing). */
    data class WebPage(val host: String) : QrPayload

    companion object {
        private val HEX8 = Regex("^[0-9a-fA-F]{8}$")
        private val HEX12 = Regex("^[0-9a-fA-F]{12}$")
        private val B64URL = Regex("^[A-Za-z0-9_-]{16,64}$")

        /** Parse a scanned QR text; null when it is not one of ours (ux.md §4 "QR non valido"). */
        fun parse(text: String): QrPayload? {
            val t = text.trim()
            return when {
                t.startsWith("f1d0://", ignoreCase = true) -> parseApp(t)
                t.startsWith("WIFI:", ignoreCase = true) -> parseWifi(t)
                t.startsWith("http://", ignoreCase = true) -> parseWeb(t)
                else -> null
            }
        }

        private fun parseApp(t: String): AppPairing? {
            val uri = runCatching { URI(t) }.getOrNull() ?: return null
            if (uri.host != "p") return null
            val q = query(uri.rawQuery ?: return null)
            val v = q["v"]?.toIntOrNull() ?: return null
            val id = q["i"]?.takeIf { HEX8.matches(it) } ?: return null
            val a = q["a"]?.takeIf { HEX12.matches(it) } ?: return null
            val k = q["k"]?.takeIf { B64URL.matches(it) } ?: return null
            if (v != 1) return null
            return AppPairing(v, id.lowercase(), a.uppercase(), q["h"]?.takeIf { it.isNotBlank() }, k)
        }

        private fun parseWifi(t: String): SetupWifi? {
            val fields = mutableMapOf<String, String>()
            var i = 5
            while (i < t.length) {
                val colon = t.indexOf(':', i)
                if (colon < 0) break
                val key = t.substring(i, colon)
                val sb = StringBuilder()
                var j = colon + 1
                while (j < t.length && t[j] != ';') {
                    if (t[j] == '\\' && j + 1 < t.length) j++
                    sb.append(t[j]); j++
                }
                fields[key.uppercase()] = sb.toString()
                i = j + 1
                if (i < t.length && t[i] == ';') break
            }
            val ssid = fields["S"]?.takeIf { it.isNotEmpty() } ?: return null
            if (!ssid.startsWith("F1d0-")) return null
            return SetupWifi(ssid, fields["P"]?.takeIf { it.isNotEmpty() })
        }

        private fun parseWeb(t: String): WebPage? {
            val uri = runCatching { URI(t) }.getOrNull() ?: return null
            val host = uri.host?.takeIf { it.isNotBlank() } ?: return null
            return WebPage(host.lowercase())
        }

        private fun query(raw: String): Map<String, String> = raw.split('&').mapNotNull { part ->
            val eq = part.indexOf('=')
            if (eq <= 0) null
            else part.substring(0, eq) to URLDecoder.decode(part.substring(eq + 1), "UTF-8")
        }.toMap()
    }
}
