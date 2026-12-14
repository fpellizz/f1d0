package io.github.fpellizz.f1d0.ble

import io.github.fpellizz.f1d0.ble.BleProtocol.toHex
import io.github.fpellizz.f1d0.core.model.LifeStage
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.MoodDuration
import io.github.fpellizz.f1d0.core.model.MoodMode
import io.github.fpellizz.f1d0.core.model.NotifyEvent
import io.github.fpellizz.f1d0.core.model.NotifyType
import io.github.fpellizz.f1d0.core.model.PetAction
import io.github.fpellizz.f1d0.core.model.Scene
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class BleProtocolTest {

    private fun b(vararg v: Int) = ByteArray(v.size) { v[it].toByte() }

    @Test fun uuids() {
        assertEquals("f1d00010-6a1b-4c3e-9d2f-5e8b7c6a4d30", BleProtocol.SERVICE.toString())
        assertEquals("f1d00015-6a1b-4c3e-9d2f-5e8b7c6a4d30", BleProtocol.CHR_AUTH.toString())
    }

    @Test fun cmd() {
        assertArrayEquals(b(0x01, 0xFF), BleProtocol.cmdMood(null, MoodDuration.TEN_SECONDS))
        assertArrayEquals(b(0x01, 8, 1, 60, 0), BleProtocol.cmdMood(Mood.LOVE, MoodDuration.ONE_MINUTE))
        assertArrayEquals(b(0x01, 4, 2, 0, 0), BleProtocol.cmdMood(Mood.ANGRY, MoodDuration.UNTIL_AUTO))
        assertArrayEquals(b(0x02, 3), BleProtocol.cmdAction(PetAction.Surprise))
        assertArrayEquals(b(0x03, 17), BleProtocol.cmdAction(PetAction.PlayScene(Scene.PEEK)))
        assertArrayEquals(b(0x04, 8), BleProtocol.cmdAction(PetAction.ShowClock))
        assertArrayEquals(b(0x05), BleProtocol.cmdAction(PetAction.Find))
    }

    @Test fun notifyPayload() {
        val p = BleProtocol.notify(NotifyEvent(NotifyType.MESSAGE, "Niccolò Àlvarez-Muñoz the third of his name", "WhatsApp Business App"), 0x1234)
        assertEquals(1, p[0].toInt())
        assertEquals(2, p[1].toInt())
        assertEquals(0x34, p[2].toInt())
        assertEquals(0x12, p[3].toInt())
        val flen = p[4].toInt()
        assertEquals(23, flen)
        assertEquals("Niccolo Alvarez-Munoz t", String(p, 5, flen, Charsets.US_ASCII))
        val alen = p[5 + flen].toInt()
        assertEquals(15, alen)
        assertTrue(p.size <= 45)
        val empty = BleProtocol.notify(NotifyEvent(NotifyType.CALL_END), 1)
        assertArrayEquals(b(1, 4, 1, 0, 0, 0), empty)
    }

    @Test fun transliterate() {
        assertEquals("perche cosi, Francois", BleProtocol.transliterate("perché così, François"))
        assertEquals("Strasse", BleProtocol.transliterate("Straße"))
        assertEquals("Ciao", BleProtocol.transliterate("Ciao 👋"))
    }

    @Test fun status() {
        val raw = b(1, 1, 2, 9, 80, 40, 10, 0x45, 1, 2, (-60) and 0xFF, 0, 192, 168, 1, 20, 0x10, 0x00, 0x05, 0x01)
        val s = BleProtocol.parseStatus(raw)!!
        assertEquals(Mood.HAPPY, s.mood)
        assertEquals(MoodMode.UNTIL_AUTO, s.moodMode)
        assertEquals(Scene.READ, s.scene)
        assertEquals(80, s.energy)
        assertTrue(s.night && s.phoneNear && s.wifiConnected && !s.napping)
        assertEquals(LifeStage.YOUNG, s.stage)
        assertEquals(-60, s.wifiRssi)
        assertEquals("192.168.1.20", s.ip)
        assertEquals(16, s.diarySeq)
        assertEquals(0x0105, s.statusSeq)
        // notification scenes (18-21) are not playable: no Scene
        raw[3] = 20
        assertNull(BleProtocol.parseStatus(raw)!!.scene)
        assertNull(BleProtocol.parseStatus(raw.copyOf(19)))
    }

    @Test fun auth() {
        assertEquals(BleProtocol.AuthState.NeedsQr, BleProtocol.parseAuth(b(1, 0)))
        val tok = BleProtocol.parseAuth(b(1, 2, *IntArray(16) { it }))
        assertEquals("000102030405060708090a0b0c0d0e0f", (tok as BleProtocol.AuthState.Token).hex)
        assertNull(BleProtocol.parseAuth(b(2, 2)))
    }

    @Test fun proofMatchesPythonVector() {
        // python: hmac.new(bytes(range(16)), b'f1d0-pair' + bytes(range(16,32)) + b'1a2b3c4d', sha256)
        val mac = BleProtocol.proof("AAECAwQFBgcICQoLDA0ODw", ByteArray(16) { (16 + it).toByte() }, "1A2B3C4D")
        assertEquals("84fb471862b2dbe66bf73c4b424c0ce8", mac.toHex())
        val w = BleProtocol.authWrite(mac, "Pixel 9")
        assertEquals(1 + 16 + 1 + 7, w.size)
        assertEquals(7, w[17].toInt())
    }

    @Test fun info() {
        val i = BleProtocol.parseInfo(
            """{"p":"1.0","fw":"v0.18.0","id":"1a2b3c4d","name":"Figaro","animal":"dog","color":"b15cff","sex":"m","host":"figaro","ip":"192.168.1.20","net":1,"apps":1}""".toByteArray(),
        )!!
        assertEquals("Figaro", i.name)
        assertEquals(1, i.protocolMajor)
        assertEquals("E8:3D:C1:D2:72:08", BleProtocol.macWithColons("e83dc1d27208"))
    }
}
