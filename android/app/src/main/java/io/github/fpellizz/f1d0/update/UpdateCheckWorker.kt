package io.github.fpellizz.f1d0.update

import android.Manifest
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.pm.PackageManager
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import androidx.work.Constraints
import androidx.work.CoroutineWorker
import androidx.work.ExistingPeriodicWorkPolicy
import androidx.work.NetworkType
import androidx.work.PeriodicWorkRequestBuilder
import androidx.work.WorkManager
import androidx.work.WorkerParameters
import dagger.hilt.EntryPoint
import dagger.hilt.InstallIn
import dagger.hilt.android.EntryPointAccessors
import dagger.hilt.components.SingletonComponent
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.AppUpdater
import io.github.fpellizz.f1d0.core.UpdateState
import java.util.concurrent.TimeUnit

/** Daily check of GitHub for a new app release; posts a system notification when there is one. */
class UpdateCheckWorker(context: Context, params: WorkerParameters) : CoroutineWorker(context, params) {

    @EntryPoint
    @InstallIn(SingletonComponent::class)
    interface Deps {
        fun appUpdater(): AppUpdater
    }

    override suspend fun doWork(): Result {
        val updater = EntryPointAccessors.fromApplication(applicationContext, Deps::class.java).appUpdater()
        updater.check()
        val st = updater.state.value
        if (st is UpdateState.Available) notifyAvailable(st.version)
        return if (st is UpdateState.Error) Result.retry() else Result.success()
    }

    private fun notifyAvailable(version: String) {
        val ctx = applicationContext
        if (ctx.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) return
        val nm = ctx.getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(
            NotificationChannel(CHANNEL, ctx.getString(R.string.svc_update_channel), NotificationManager.IMPORTANCE_DEFAULT),
        )
        val launch = ctx.packageManager.getLaunchIntentForPackage(ctx.packageName)
            ?.putExtra(EXTRA_OPEN_UPDATE, true)
        val pi = launch?.let { PendingIntent.getActivity(ctx, 1, it, PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT) }
        val n = NotificationCompat.Builder(ctx, CHANNEL)
            .setSmallIcon(R.drawable.ic_launcher_monochrome)
            .setContentTitle(ctx.getString(R.string.svc_update_title))
            .setContentText(ctx.getString(R.string.svc_update_text, version))
            .setContentIntent(pi)
            .setAutoCancel(true)
            .build()
        runCatching { NotificationManagerCompat.from(ctx).notify(NOTIFICATION_ID, n) }
    }

    companion object {
        const val CHANNEL = "app_update"
        const val NOTIFICATION_ID = 4201
        /** Extra on the launch intent: the UI may open the update screen. */
        const val EXTRA_OPEN_UPDATE = "io.github.fpellizz.f1d0.OPEN_UPDATE"
        private const val WORK = "app-update-check"

        fun schedule(context: Context) {
            val req = PeriodicWorkRequestBuilder<UpdateCheckWorker>(1, TimeUnit.DAYS)
                .setConstraints(Constraints.Builder().setRequiredNetworkType(NetworkType.UNMETERED).build())
                .build()
            WorkManager.getInstance(context).enqueueUniquePeriodicWork(WORK, ExistingPeriodicWorkPolicy.KEEP, req)
        }
    }
}
