package io.github.fpellizz.f1d0.data.github

import io.github.fpellizz.f1d0.data.http.await
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json
import okhttp3.OkHttpClient
import okhttp3.Request
import java.io.IOException
import java.time.Instant

@Serializable
data class GhAsset(
    val name: String = "",
    val size: Long = 0,
    @SerialName("browser_download_url") val url: String = "",
)

@Serializable
data class GhRelease(
    @SerialName("tag_name") val tag: String = "",
    val name: String? = null,
    val body: String? = null,
    val draft: Boolean = false,
    val prerelease: Boolean = false,
    @SerialName("published_at") val publishedAt: String? = null,
    val assets: List<GhAsset> = emptyList(),
) {
    val publishedAtMillis: Long? get() = publishedAt?.let { runCatching { Instant.parse(it).toEpochMilli() }.getOrNull() }
}

/** Semantic version MAJOR.MINOR.PATCH (pre-release/build suffixes ignored for ordering). */
data class SemVer(val major: Int, val minor: Int, val patch: Int) : Comparable<SemVer> {
    override fun compareTo(other: SemVer) = compareValuesBy(this, other, { it.major }, { it.minor }, { it.patch })
    override fun toString() = "$major.$minor.$patch"

    companion object {
        private val RE = Regex("""^v?(\d+)\.(\d+)\.(\d+)(?:[-+].*)?$""")
        fun parse(s: String): SemVer? = RE.matchEntire(s.trim())?.destructured?.let { (a, b, c) ->
            runCatching { SemVer(a.toInt(), b.toInt(), c.toInt()) }.getOrNull()
        }
    }
}

/** Release selection rules (pure, unit-tested). */
object ReleaseSelector {
    private val APP_TAG = Regex("""^app-v(\d+\.\d+\.\d+)$""")
    private val FW_TAG = Regex("""^v(\d+\.\d+\.\d+)$""")

    fun appAssetName(version: String) = "f1d0-app-v$version.apk"

    /** Newest published, non-prerelease `app-vX.Y.Z` release that has its APK asset. */
    fun latestApp(releases: List<GhRelease>): Pair<GhRelease, SemVer>? = releases
        .asSequence()
        .filter { !it.draft && !it.prerelease }
        .mapNotNull { r -> APP_TAG.matchEntire(r.tag)?.groupValues?.get(1)?.let(SemVer::parse)?.let { r to it } }
        .filter { (r, v) -> r.assets.any { it.name == appAssetName(v.toString()) } }
        .maxByOrNull { it.second }

    /** Newest published, non-prerelease firmware release (`vX.Y.Z`, never `app-v…`). */
    fun latestFirmware(releases: List<GhRelease>): Pair<GhRelease, SemVer>? = releases
        .asSequence()
        .filter { !it.draft && !it.prerelease }
        .mapNotNull { r -> FW_TAG.matchEntire(r.tag)?.groupValues?.get(1)?.let(SemVer::parse)?.let { r to it } }
        .maxByOrNull { it.second }

    /** True if [candidate] is newer than the running [current] (e.g. `0.1.0-debug`). */
    fun isNewer(candidate: SemVer, current: String): Boolean {
        val cur = SemVer.parse(current) ?: return true
        return candidate > cur
    }
}

/** `api.github.com` releases of the public repository (no token: 60 requests/hour per IP). */
class GitHubReleases(private val http: OkHttpClient, private val repo: String = REPO) {
    private val json = Json { ignoreUnknownKeys = true; coerceInputValues = true }

    suspend fun list(): List<GhRelease> = withContext(Dispatchers.IO) {
        val req = Request.Builder()
            .url("https://api.github.com/repos/$repo/releases?per_page=30")
            .header("Accept", "application/vnd.github+json")
            .header("X-GitHub-Api-Version", "2022-11-28")
            .build()
        http.newCall(req).await().use { r ->
            if (!r.isSuccessful) throw IOException("GitHub HTTP ${r.code}")
            json.decodeFromString<List<GhRelease>>(r.body.string())
        }
    }

    companion object {
        const val REPO = "fpellizz/f1d0"
    }
}
