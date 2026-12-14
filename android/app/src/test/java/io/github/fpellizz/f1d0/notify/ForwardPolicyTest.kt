package io.github.fpellizz.f1d0.notify

import io.github.fpellizz.f1d0.core.ForwardSettings
import io.github.fpellizz.f1d0.core.KnownApps
import io.github.fpellizz.f1d0.core.model.NotifyType
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.time.LocalTime

class ForwardPolicyTest {

    private val on = ForwardSettings(enabled = true)
    private val noon = LocalTime.NOON

    private fun msg(key: String = "k", pkg: String = "com.whatsapp", sender: String? = "Anna") =
        PostedNotification(pkg, key, "msg", ongoing = false, groupSummary = false, callType = 0, hasFullScreenIntent = false, sender = sender, appLabel = "WhatsApp")

    private fun call(type: Int) =
        PostedNotification("com.google.android.dialer", "call", "call", ongoing = true, groupSummary = false, callType = type, hasFullScreenIntent = type == 1, sender = "Mamma", appLabel = "Telefono")

    @Test fun messageNoSenderByDefaultAndDedupe() {
        val p = ForwardPolicy("me")
        val ev = p.onPosted(msg(), on, 0, noon)!!
        assertEquals(NotifyType.MESSAGE, ev.type)
        assertNull(ev.from)
        assertEquals("WhatsApp", ev.app)
        assertNull(p.onPosted(msg(), on, 30_000, noon))
        assertEquals("Anna", p.onPosted(msg(), on.copy(includeSender = true), 61_000, noon)?.from)
    }

    @Test fun filters() {
        val p = ForwardPolicy("me")
        assertNull(p.onPosted(msg(), ForwardSettings(enabled = false), 0, noon))
        assertNull(p.onPosted(msg(pkg = "com.other"), on, 0, noon))
        assertNull(p.onPosted(msg(pkg = "me"), on.copy(apps = setOf("me")), 0, noon))
        assertNull(p.onPosted(msg().copy(groupSummary = true), on, 0, noon))
        assertEquals(NotifyType.MAIL, p.onPosted(msg(pkg = "com.google.android.gm"), on, 0, noon)?.type)
    }

    @Test fun rateLimit() {
        val p = ForwardPolicy("me")
        val sent = (0 until 10).count { p.onPosted(msg(key = "k$it"), on, it * 1_000L, noon) != null }
        assertEquals(ForwardPolicy.RATE_MAX, sent)
        assertTrue(p.onPosted(msg(key = "late"), on, 70_000, noon) != null)
    }

    @Test fun callRingThenAnswered() {
        val p = ForwardPolicy("me")
        assertEquals(NotifyType.CALL, p.onPosted(call(1), on, 0, noon)?.type)
        assertNull(p.onPosted(call(1), on, 100, noon)) // same ringing call re-posted
        assertEquals(NotifyType.CALL_END, p.onPosted(call(2), on, 5_000, noon)?.type)
        assertNull(p.onRemoved("com.google.android.dialer", "call", "call", null))
    }

    @Test fun callMissedRemoved() {
        val p = ForwardPolicy("me")
        p.onPosted(call(1), on, 0, noon)
        assertEquals(NotifyType.CALL_END, p.onRemoved("com.google.android.dialer", "call", "call", null)?.type)
        assertNull(p.onPosted(call(1), on.copy(calls = false), 0, noon))
    }

    @Test fun knownAppsSendStableId() {
        val p = ForwardPolicy("me")
        val all = on.copy(apps = KnownApps.ALL.map { it.packageName }.toSet())
        assertEquals("WhatsApp", p.onPosted(msg(key = "a", pkg = "com.whatsapp.w4b").copy(appLabel = "WhatsApp Business"), all, 0, noon)?.app)
        assertEquals("Telegram", p.onPosted(msg(key = "b", pkg = "org.thunderdog.challegram"), all, 0, noon)?.app)
        assertEquals("Messenger", p.onPosted(msg(key = "c", pkg = "com.facebook.orca"), all, 0, noon)?.app)
        assertEquals("Instagram", p.onPosted(msg(key = "d", pkg = "com.instagram.android"), all, 0, noon)?.app)
        // a WhatsApp call: the id too, so the handset takes the app colour
        val waCall = call(1).copy(packageName = "com.whatsapp", key = "wa", appLabel = "WhatsApp Business?")
        assertEquals("WhatsApp", p.onPosted(waCall, all, 0, noon)?.app)
        assertEquals("WhatsApp", p.onRemoved("com.whatsapp", "wa", "call", null)?.app)
        // unknown app: its own label
        assertEquals("Telefono", p.onPosted(call(1), all, 0, noon)?.app)
        assertTrue(KnownApps.ALL.all { it.id.length <= 15 && it.id.all { c -> c.code in 0x20..0x7E } })
        assertFalse("com.instagram.android" in KnownApps.DEFAULT_SELECTED)
        assertTrue("com.facebook.orca" in KnownApps.DEFAULT_SELECTED)
    }

    @Test fun quietHours() {
        val s = on.copy(quietFrom = LocalTime.of(23, 0), quietTo = LocalTime.of(7, 0))
        assertTrue(ForwardPolicy.quiet(s, LocalTime.of(23, 30)))
        assertTrue(ForwardPolicy.quiet(s, LocalTime.of(6, 59)))
        assertFalse(ForwardPolicy.quiet(s, LocalTime.of(7, 0)))
        assertFalse(ForwardPolicy.quiet(s, noon))
        val day = on.copy(quietFrom = LocalTime.of(9, 0), quietTo = LocalTime.of(13, 0))
        assertTrue(ForwardPolicy.quiet(day, noon))
        assertNull(ForwardPolicy("me").onPosted(msg(), day, 0, noon))
    }
}
