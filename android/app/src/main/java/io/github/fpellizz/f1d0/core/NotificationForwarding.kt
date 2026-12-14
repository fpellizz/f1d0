package io.github.fpellizz.f1d0.core

import android.content.Intent
import io.github.fpellizz.f1d0.core.model.NotifyType
import io.github.fpellizz.f1d0.core.model.PetId
import kotlinx.coroutines.flow.Flow
import java.time.LocalTime

/**
 * Forwarding of phone notifications to the pets (architettura-android.md §5). Only the type,
 * the app label and (optionally) the sender leave the phone, never the text.
 */
interface NotificationForwarding {
    val settings: Flow<ForwardSettings>

    suspend fun update(transform: (ForwardSettings) -> ForwardSettings)

    /** The user granted notification access to the app's listener service. */
    fun hasListenerAccess(): Boolean

    /** Settings page where the user grants notification access. */
    fun accessSettingsIntent(): Intent

    /** Send a test notification of [type] to the target pets. */
    suspend fun sendTest(type: NotifyType): Result<Unit>
}

data class ForwardSettings(
    val enabled: Boolean = false,
    /** Package names of the apps to forward. */
    val apps: Set<String> = KnownApps.DEFAULT_SELECTED,
    val includeSender: Boolean = false,
    /** Forward incoming calls (ringing / ended). */
    val calls: Boolean = true,
    /** Quiet hours; both null = none. Wraps midnight when from > to. */
    val quietFrom: LocalTime? = null,
    val quietTo: LocalTime? = null,
    /** Pets that receive notifications; empty = all paired pets with notifications enabled. */
    val targets: Set<PetId> = emptySet(),
)

/**
 * An app whose notifications can be forwarded. [id] is what F1d0 receives as `app` (BLE NOTIFY
 * and `/api/notify`): a stable short name (<= 15 ASCII chars) that the firmware maps to the
 * app's icon on the face (notify_app_kind() in notify.c), and its caption when there is no sender.
 */
data class KnownApp(
    val packageName: String,
    val label: String,
    val type: NotifyType,
    val id: String = label,
    /** Selected when the user has not chosen yet; off for chatty social apps. */
    val byDefault: Boolean = true,
)

object KnownApps {
    val ALL: List<KnownApp> = listOf(
        KnownApp("com.google.android.gm", "Gmail", NotifyType.MAIL),
        KnownApp("com.google.android.apps.messaging", "Messages", NotifyType.MESSAGE),
        KnownApp("com.whatsapp", "WhatsApp", NotifyType.MESSAGE),
        KnownApp("com.whatsapp.w4b", "WhatsApp Business", NotifyType.MESSAGE, id = "WhatsApp"),
        KnownApp("org.telegram.messenger", "Telegram", NotifyType.MESSAGE),
        KnownApp("org.thunderdog.challegram", "Telegram X", NotifyType.MESSAGE, id = "Telegram"),
        KnownApp("com.facebook.orca", "Messenger", NotifyType.MESSAGE),
        KnownApp("org.thoughtcrime.securesms", "Signal", NotifyType.MESSAGE),
        KnownApp("com.instagram.android", "Instagram", NotifyType.MESSAGE, byDefault = false),
        KnownApp("com.facebook.katana", "Facebook", NotifyType.MESSAGE, byDefault = false),
        KnownApp("com.microsoft.office.outlook", "Outlook", NotifyType.MAIL),
    )

    val DEFAULT_SELECTED: Set<String> = ALL.filter { it.byDefault }.map { it.packageName }.toSet()

    fun byPackage(pkg: String): KnownApp? = ALL.firstOrNull { it.packageName == pkg }

    /** What to send as `app` for a notification of [pkg]: the known id, else the app's label. */
    fun appId(pkg: String, label: String?): String? = byPackage(pkg)?.id ?: label
}
