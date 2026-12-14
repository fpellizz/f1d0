package io.github.fpellizz.f1d0.notify

import android.app.Notification
import android.content.pm.PackageManager
import android.os.Build
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import dagger.hilt.android.AndroidEntryPoint
import javax.inject.Inject

/**
 * Reads phone notifications for F1d0. Only package, category, call state and (optionally) the
 * title leave this class; the text is never read (architettura-android.md §5.2).
 */
@AndroidEntryPoint
class F1d0NotificationListener : NotificationListenerService() {

    @Inject lateinit var dispatcher: NotifyDispatcher

    override fun onNotificationPosted(sbn: StatusBarNotification) {
        val n = sbn.notification ?: return
        val extras = n.extras
        val group = extras.getBoolean(Notification.EXTRA_IS_GROUP_CONVERSATION, false)
        dispatcher.posted(
            PostedNotification(
                packageName = sbn.packageName,
                key = sbn.key,
                category = n.category,
                ongoing = sbn.isOngoing,
                groupSummary = n.flags and Notification.FLAG_GROUP_SUMMARY != 0,
                callType = extras.getInt(Notification.EXTRA_CALL_TYPE, 0),
                hasFullScreenIntent = n.fullScreenIntent != null,
                sender = if (group) null else extras.getCharSequence(Notification.EXTRA_TITLE)?.toString()?.take(40),
                appLabel = label(sbn.packageName),
            ),
        )
    }

    override fun onNotificationRemoved(sbn: StatusBarNotification) {
        dispatcher.removed(sbn.packageName, sbn.key, sbn.notification?.category, label(sbn.packageName))
    }

    private fun label(pkg: String): String? = runCatching {
        val info = if (Build.VERSION.SDK_INT >= 33) {
            packageManager.getApplicationInfo(pkg, PackageManager.ApplicationInfoFlags.of(0))
        } else {
            @Suppress("DEPRECATION")
            packageManager.getApplicationInfo(pkg, 0)
        }
        packageManager.getApplicationLabel(info).toString()
    }.getOrNull()
}
