package io.github.fpellizz.f1d0.ui.settings

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.OkHttpClient
import okhttp3.Request
import java.io.IOException
import java.util.concurrent.TimeUnit

/** A city found by Open-Meteo geocoding. */
data class GeoResult(
    val name: String,
    val admin1: String?,
    val country: String?,
    val lat: Double,
    val lon: Double,
    /** IANA zone (e.g. `Europe/Rome`), used to suggest a preset. */
    val ianaZone: String?,
) {
    /** "Padova (Veneto, Italia)". */
    val label: String get() = listOfNotNull(admin1?.takeIf { it.isNotBlank() }, country?.takeIf { it.isNotBlank() })
        .joinToString(", ").let { if (it.isEmpty()) name else "$name ($it)" }
}

@Serializable
private data class GeoResponse(val results: List<GeoItem> = emptyList())

@Serializable
private data class GeoItem(
    val name: String,
    val latitude: Double,
    val longitude: Double,
    val country: String? = null,
    val admin1: String? = null,
    val timezone: String? = null,
)

/** Open-Meteo geocoding, called from the phone (like the board's web page does). */
internal object GeocodingClient {
    private val client = OkHttpClient.Builder()
        .callTimeout(10, TimeUnit.SECONDS)
        .build()
    private val json = Json { ignoreUnknownKeys = true }

    /** Main-safe. Empty list = no city found; failure = no internet / bad answer. */
    suspend fun search(query: String, language: String): Result<List<GeoResult>> = withContext(Dispatchers.IO) {
        runCatching {
            val url = "https://geocoding-api.open-meteo.com/v1/search".toHttpUrl().newBuilder()
                .addQueryParameter("count", "6")
                .addQueryParameter("language", language)
                .addQueryParameter("name", query)
                .build()
            client.newCall(Request.Builder().url(url).build()).execute().use { r ->
                if (!r.isSuccessful) throw IOException("HTTP ${r.code}")
                val body = r.body?.string() ?: throw IOException("empty")
                json.decodeFromString<GeoResponse>(body).results.map {
                    GeoResult(it.name, it.admin1, it.country, it.latitude, it.longitude, it.timezone)
                }
            }
        }
    }
}

/** POSIX presets of the board's page (`tz_ce` … `UTC0`). */
internal data class TzPreset(val posix: String, val label: Int)

internal val TZ_PRESETS = listOf(
    TzPreset("CET-1CEST,M3.5.0,M10.5.0/3", io.github.fpellizz.f1d0.R.string.set_tz_ce),
    TzPreset("GMT0BST,M3.5.0/1,M10.5.0", io.github.fpellizz.f1d0.R.string.set_tz_uk),
    TzPreset("EET-2EEST,M3.5.0/3,M10.5.0/4", io.github.fpellizz.f1d0.R.string.set_tz_ee),
    TzPreset("EST5EDT,M3.2.0,M11.1.0", io.github.fpellizz.f1d0.R.string.set_tz_use),
    TzPreset("PST8PDT,M3.2.0,M11.1.0", io.github.fpellizz.f1d0.R.string.set_tz_usw),
    TzPreset("UTC0", io.github.fpellizz.f1d0.R.string.set_tz_utc),
)

internal fun tzName(context: android.content.Context, posix: String): String? =
    TZ_PRESETS.firstOrNull { it.posix == posix }?.let { context.getString(it.label) }

/** Best preset for an IANA zone returned by the geocoder, null when unsure. */
internal fun presetForIana(zone: String?): String? {
    val z = zone ?: return null
    return when {
        z == "UTC" || z == "Etc/UTC" -> "UTC0"
        z in setOf("Europe/London", "Europe/Dublin", "Europe/Lisbon", "Atlantic/Canary", "Atlantic/Madeira") -> TZ_PRESETS[1].posix
        z in setOf("Europe/Athens", "Europe/Helsinki", "Europe/Kiev", "Europe/Kyiv", "Europe/Bucharest", "Europe/Sofia", "Europe/Riga", "Europe/Tallinn", "Europe/Vilnius", "Asia/Nicosia") -> TZ_PRESETS[2].posix
        z in setOf("America/New_York", "America/Toronto", "America/Detroit") -> TZ_PRESETS[3].posix
        z in setOf("America/Los_Angeles", "America/Vancouver") -> TZ_PRESETS[4].posix
        z.startsWith("Europe/") && z !in setOf("Europe/Moscow", "Europe/Istanbul", "Europe/Minsk") -> TZ_PRESETS[0].posix
        else -> null
    }
}
