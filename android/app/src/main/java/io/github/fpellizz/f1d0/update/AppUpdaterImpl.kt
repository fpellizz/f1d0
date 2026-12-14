package io.github.fpellizz.f1d0.update

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInstaller
import androidx.core.net.toUri
import android.provider.Settings
import android.util.Log
import io.github.fpellizz.f1d0.BuildConfig
import io.github.fpellizz.f1d0.core.AppUpdater
import io.github.fpellizz.f1d0.core.UpdateState
import io.github.fpellizz.f1d0.data.github.GhAsset
import io.github.fpellizz.f1d0.data.github.GitHubReleases
import io.github.fpellizz.f1d0.data.github.ReleaseSelector
import io.github.fpellizz.f1d0.data.http.await
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.withContext
import okhttp3.OkHttpClient
import okhttp3.Request
import java.io.File
import java.io.IOException
import java.util.concurrent.TimeUnit

/**
 * Self-update from GitHub releases `app-vX.Y.Z` (asset `f1d0-app-vX.Y.Z.apk`), installed with a
 * PackageInstaller session. The system checks that the APK has the same signing key.
 */
class AppUpdaterImpl(
    private val context: Context,
    private val github: GitHubReleases,
    http: OkHttpClient,
    private val currentVersion: String = BuildConfig.VERSION_NAME,
) : AppUpdater {

    private val download = http.newBuilder().readTimeout(60, TimeUnit.SECONDS).build()
    private val _state = MutableStateFlow<UpdateState>(UpdateState.Idle)
    override val state: StateFlow<UpdateState> = _state.asStateFlow()

    private var available: Pair<String, GhAsset>? = null

    init {
        installStatus = { ok, msg ->
            _state.value = if (ok) UpdateState.Idle else UpdateState.Error(msg ?: "install failed")
        }
    }

    override suspend fun check() {
        _state.value = UpdateState.Checking
        _state.value = try {
            val latest = ReleaseSelector.latestApp(github.list())
            if (latest == null || !ReleaseSelector.isNewer(latest.second, currentVersion)) {
                available = null
                UpdateState.UpToDate(currentVersion)
            } else {
                val (rel, ver) = latest
                val asset = rel.assets.first { it.name == ReleaseSelector.appAssetName(ver.toString()) }
                available = ver.toString() to asset
                UpdateState.Available(ver.toString(), rel.body?.trim()?.ifEmpty { null }, asset.size)
            }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            UpdateState.Error(e.message ?: "GitHub not reachable")
        }
    }

    override suspend fun downloadAndInstall() {
        if (available == null) check()
        val (version, asset) = available ?: return
        if (!context.packageManager.canRequestPackageInstalls()) {
            _state.value = UpdateState.NeedsInstallPermission
            return
        }
        try {
            val apk = fetch(asset, version)
            _state.value = UpdateState.ReadyToInstall
            install(apk)
        } catch (e: CancellationException) {
            _state.value = UpdateState.Available(version, null, asset.size)
            throw e
        } catch (e: Exception) {
            Log.w(TAG, "update failed", e)
            _state.value = UpdateState.Error(e.message ?: "download failed")
        }
    }

    override fun installPermissionIntent(): Intent =
        Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, "package:${context.packageName}".toUri())
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)

    private suspend fun fetch(asset: GhAsset, version: String): File = withContext(Dispatchers.IO) {
        if (!asset.url.startsWith("https://github.com/")) throw IOException("unexpected download URL")
        val dir = File(context.cacheDir, "update").apply { mkdirs() }
        dir.listFiles()?.forEach { it.delete() }
        val out = File(dir, ReleaseSelector.appAssetName(version))
        _state.value = UpdateState.Downloading(0f)
        download.newCall(Request.Builder().url(asset.url).build()).await().use { r ->
            if (!r.isSuccessful) throw IOException("HTTP ${r.code}")
            val total = r.body.contentLength().takeIf { it > 0 } ?: asset.size
            r.body.byteStream().use { input ->
                out.outputStream().use { output ->
                    val buf = ByteArray(64 * 1024)
                    var done = 0L
                    var lastPct = -1
                    while (true) {
                        val n = input.read(buf)
                        if (n < 0) break
                        output.write(buf, 0, n)
                        done += n
                        val pct = if (total > 0) (done * 100 / total).toInt() else 0
                        if (pct != lastPct) {
                            lastPct = pct
                            _state.value = UpdateState.Downloading((pct / 100f).coerceIn(0f, 1f))
                        }
                    }
                }
            }
        }
        if (asset.size > 0 && out.length() != asset.size) throw IOException("incomplete download")
        out
    }

    private suspend fun install(apk: File) = withContext(Dispatchers.IO) {
        val pi = context.packageManager.packageInstaller
        val params = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL).apply {
            setAppPackageName(context.packageName)
            setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED)
        }
        val id = pi.createSession(params)
        pi.openSession(id).use { s ->
            s.openWrite("base.apk", 0, apk.length()).use { o -> apk.inputStream().use { it.copyTo(o) }; s.fsync(o) }
            val intent = Intent(context, InstallResultReceiver::class.java).setPackage(context.packageName)
            val sender = PendingIntent.getBroadcast(
                context, id, intent, PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_MUTABLE,
            ).intentSender
            s.commit(sender)
        }
    }

    companion object {
        private const val TAG = "F1d0Update"

        /** Set by the singleton updater, called by [InstallResultReceiver]. */
        @Volatile internal var installStatus: (Boolean, String?) -> Unit = { _, _ -> }
    }
}

/** Result of the PackageInstaller session: asks the user to confirm, reports errors. */
class InstallResultReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        when (val status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)) {
            PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                @Suppress("DEPRECATION")
                val confirm = intent.getParcelableExtra<Intent>(Intent.EXTRA_INTENT) ?: return
                context.startActivity(confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            }
            PackageInstaller.STATUS_SUCCESS -> AppUpdaterImpl.installStatus(true, null)
            else -> AppUpdaterImpl.installStatus(false, intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE) ?: "status $status")
        }
    }
}
