package io.github.fpellizz.f1d0.core

import io.github.fpellizz.f1d0.core.pairing.QrPayload
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class QrPayloadTest {

    @Test
    fun appPairing() {
        val p = QrPayload.parse("f1d0://p?v=1&i=1A2B3C4D&a=e83dc1d27208&h=figaro&k=Q2Vf8sK1mZpX0aLr3tYw9A")
        assertEquals(
            QrPayload.AppPairing(1, "1a2b3c4d", "E83DC1D27208", "figaro", "Q2Vf8sK1mZpX0aLr3tYw9A"),
            p,
        )
    }

    @Test
    fun appPairingRejectsBadFields() {
        assertNull(QrPayload.parse("f1d0://p?v=1&i=xyz&a=e83dc1d27208&k=Q2Vf8sK1mZpX0aLr3tYw9A"))
        assertNull(QrPayload.parse("f1d0://p?v=2&i=1a2b3c4d&a=e83dc1d27208&k=Q2Vf8sK1mZpX0aLr3tYw9A"))
        assertNull(QrPayload.parse("f1d0://x?v=1&i=1a2b3c4d&a=e83dc1d27208&k=Q2Vf8sK1mZpX0aLr3tYw9A"))
    }

    @Test
    fun setupWifi() {
        assertEquals(QrPayload.SetupWifi("F1d0-AB12", "pa;ss"), QrPayload.parse("WIFI:T:WPA;S:F1d0-AB12;P:pa\\;ss;;"))
        assertNull(QrPayload.parse("WIFI:T:WPA;S:HomeNet;P:secret;;"))
    }

    @Test
    fun webPage() {
        assertEquals(QrPayload.WebPage("192.168.4.1"), QrPayload.parse("http://192.168.4.1/"))
        assertEquals(QrPayload.WebPage("luna.local"), QrPayload.parse("http://Luna.local/"))
        assertNull(QrPayload.parse("https://example.com"))
        assertNull(QrPayload.parse("hello"))
    }
}
