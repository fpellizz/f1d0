package io.github.fpellizz.f1d0.notify

import io.github.fpellizz.f1d0.core.ForwardSettings
import io.github.fpellizz.f1d0.core.KnownApps
import io.github.fpellizz.f1d0.core.model.NotifyEvent
import io.github.fpellizz.f1d0.core.model.NotifyType
import java.time.LocalTime

/** What the listener extracts from a StatusBarNotification (never the text). */
data class PostedNotification(
    val packageName: String,
    val key: String,
    val category: String?,
    val ongoing: Boolean,
    val groupSummary: Boolean,
    /** `Notification.EXTRA_CALL_TYPE`: 1 incoming, 2 ongoing, 3 screening; 0 if absent. */
    val callType: Int,
    val hasFullScreenIntent: Boolean,
    /** Title (sender for 1:1 chats and mail), null for group conversations. */
    val sender: String?,
    val appLabel: String?,
)

/**
 * Pure decision logic of the forwarding (architettura-android.md §5): classification, calls
 * state machine, dedupe, rate limit, quiet hours. Not thread-safe: the caller serializes.
 */
class ForwardPolicy(private val ownPackage: String) {

    private val lastByKey = HashMap<String, Long>()
    private val recent = ArrayDeque<Long>()
    /** Keys of call notifications that are ringing now. */
    private val ringing = HashSet<String>()

    fun onPosted(n: PostedNotification, s: ForwardSettings, nowMillis: Long, now: LocalTime): NotifyEvent? {
        if (!s.enabled || n.packageName == ownPackage) return null
        if (isCall(n)) {
            if (!s.calls) return null
            val incoming = n.callType == CALL_INCOMING || (n.callType == 0 && n.hasFullScreenIntent)
            return if (incoming) {
                if (!ringing.add(n.key) || quiet(s, now)) null
                else NotifyEvent(NotifyType.CALL, if (s.includeSender) n.sender else null, KnownApps.appId(n.packageName, n.appLabel))
            } else if (ringing.remove(n.key)) {
                NotifyEvent(NotifyType.CALL_END, null, KnownApps.appId(n.packageName, n.appLabel)) // answered: stop the ringing face
            } else null
        }
        if (n.packageName !in s.apps || n.groupSummary || n.ongoing) return null
        if (quiet(s, now)) return null
        // WhatsApp & co. re-post the same key at every message: one forward per minute per key
        val last = lastByKey[n.key]
        if (last != null && nowMillis - last < DEDUPE_MS) return null
        while (recent.isNotEmpty() && nowMillis - recent.first() > RATE_WINDOW_MS) recent.removeFirst()
        if (recent.size >= RATE_MAX) return null
        lastByKey[n.key] = nowMillis
        recent.addLast(nowMillis)
        if (lastByKey.size > 200) lastByKey.entries.removeIf { nowMillis - it.value > DEDUPE_MS }
        val type = KnownApps.byPackage(n.packageName)?.type
            ?: if (n.category == "email") NotifyType.MAIL else NotifyType.MESSAGE
        // known apps: a stable id the firmware turns into the app's icon on the face
        return NotifyEvent(type, if (s.includeSender) n.sender else null, KnownApps.appId(n.packageName, n.appLabel))
    }

    fun onRemoved(packageName: String, key: String, category: String?, appLabel: String?): NotifyEvent? {
        if (!ringing.remove(key)) return null
        return NotifyEvent(NotifyType.CALL_END, null, KnownApps.appId(packageName, appLabel))
    }

    private fun isCall(n: PostedNotification) = n.category == "call" || n.callType != 0

    companion object {
        const val CALL_INCOMING = 1
        const val DEDUPE_MS = 60_000L
        const val RATE_WINDOW_MS = 60_000L
        const val RATE_MAX = 6

        /** Quiet hours: [from, to), wrapping midnight when from > to; equal = none. */
        fun quiet(s: ForwardSettings, now: LocalTime): Boolean {
            val from = s.quietFrom ?: return false
            val to = s.quietTo ?: return false
            if (from == to) return false
            return if (from < to) now >= from && now < to else now >= from || now < to
        }
    }
}
