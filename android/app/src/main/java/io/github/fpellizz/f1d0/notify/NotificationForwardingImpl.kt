package io.github.fpellizz.f1d0.notify

import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.provider.Settings
import androidx.core.app.NotificationManagerCompat
import androidx.datastore.core.DataStore
import androidx.datastore.preferences.core.Preferences
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.stringPreferencesKey
import io.github.fpellizz.f1d0.core.ForwardSettings
import io.github.fpellizz.f1d0.core.NotificationForwarding
import io.github.fpellizz.f1d0.core.model.NotifyEvent
import io.github.fpellizz.f1d0.core.model.NotifyType
import io.github.fpellizz.f1d0.core.model.PetId
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json
import java.time.LocalTime

/** Persisted form of [ForwardSettings]. */
@Serializable
internal data class ForwardRecord(
    val enabled: Boolean = false,
    val apps: Set<String>? = null,
    val sender: Boolean = false,
    val calls: Boolean = true,
    val quietFrom: String? = null,
    val quietTo: String? = null,
    val targets: Set<String> = emptySet(),
) {
    fun toDomain() = ForwardSettings(
        enabled = enabled,
        apps = apps ?: ForwardSettings().apps,
        includeSender = sender,
        calls = calls,
        quietFrom = quietFrom?.let { runCatching { LocalTime.parse(it) }.getOrNull() },
        quietTo = quietTo?.let { runCatching { LocalTime.parse(it) }.getOrNull() },
        targets = targets.map(::PetId).toSet(),
    )

    companion object {
        fun of(s: ForwardSettings) = ForwardRecord(
            s.enabled, s.apps, s.includeSender, s.calls, s.quietFrom?.toString(), s.quietTo?.toString(),
            s.targets.map { it.value }.toSet(),
        )
    }
}

class ForwardSettingsStore(private val ds: DataStore<Preferences>) {
    private val key = stringPreferencesKey("forward")
    private val json = Json { ignoreUnknownKeys = true }

    val settings: Flow<ForwardSettings> = ds.data.map { p ->
        p[key]?.let { runCatching { json.decodeFromString<ForwardRecord>(it) }.getOrNull() }?.toDomain() ?: ForwardSettings()
    }.distinctUntilChanged()

    suspend fun update(transform: (ForwardSettings) -> ForwardSettings) {
        ds.edit { p ->
            val cur = p[key]?.let { runCatching { json.decodeFromString<ForwardRecord>(it) }.getOrNull() }?.toDomain() ?: ForwardSettings()
            p[key] = json.encodeToString(ForwardRecord.of(transform(cur)))
        }
    }
}

class NotificationForwardingImpl(
    private val context: Context,
    private val store: ForwardSettingsStore,
    private val dispatcher: NotifyDispatcher,
) : NotificationForwarding {

    override val settings: Flow<ForwardSettings> = store.settings

    override suspend fun update(transform: (ForwardSettings) -> ForwardSettings) = store.update(transform)

    override fun hasListenerAccess(): Boolean =
        context.packageName in NotificationManagerCompat.getEnabledListenerPackages(context)

    override fun accessSettingsIntent(): Intent =
        Intent(Settings.ACTION_NOTIFICATION_LISTENER_DETAIL_SETTINGS)
            .putExtra(
                Settings.EXTRA_NOTIFICATION_LISTENER_COMPONENT_NAME,
                ComponentName(context, F1d0NotificationListener::class.java).flattenToString(),
            )
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)

    override suspend fun sendTest(type: NotifyType): Result<Unit> {
        val s = settings.first()
        val ev = NotifyEvent(type, if (s.includeSender) "F1d0" else null, "F1d0")
        return dispatcher.deliver(ev, s)
    }
}
