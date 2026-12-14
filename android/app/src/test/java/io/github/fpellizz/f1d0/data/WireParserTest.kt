package io.github.fpellizz.f1d0.data

import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.ConfigUpdate
import io.github.fpellizz.f1d0.core.model.DisplayLanguage
import io.github.fpellizz.f1d0.core.model.F1d0Error
import io.github.fpellizz.f1d0.core.model.FriendSide
import io.github.fpellizz.f1d0.core.model.GeoPoint
import io.github.fpellizz.f1d0.core.model.LifeStage
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.MoodMode
import io.github.fpellizz.f1d0.core.model.NetState
import io.github.fpellizz.f1d0.core.model.OtaPhase
import io.github.fpellizz.f1d0.core.model.WeatherKind
import io.github.fpellizz.f1d0.data.http.BoardHttp
import io.github.fpellizz.f1d0.data.http.LanOnlyInterceptor
import io.github.fpellizz.f1d0.data.http.WireParser
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class WireParserTest {

    // same shape as status_get() in firmware/main/web.c
    private val status = """
        {"mood":"happy","asleep":false,"manual":true,"time":"2026-12-14 10:21:00",
         "net":{"state":1,"ip":"192.168.1.20","host":"luna","rssi":-61,"ap":false,"reason":0,"why":"nessuno"},
         "weather":{"valid":true,"temp":7.5,"code":61,"label":"pioggia","age_s":120},
         "ble":{"near":true,"rssi":-70,"bonded":1,"pairing":false,"seen_s":12},
         "wphone":{"set":true,"near":false,"ip":""},
         "pet":{"energy":71.6,"affection":40,"fun":12,"age_d":5,"napping":false,"stage":"giovane",
                "character":"vivace e curioso","traits":[80,30,40,90],"born":1765000000,"pets":12,"plays":4,
                "flies":2,"farts":1,"arrivals":3,"longest_away_s":3600},
         "app":{"n":1,"qr":false},
         "cfg":{"name":"Luna","animal":"fox","sex":"f","lang":"en","color":"ff8800","ssid":"Casa","tz":"CET-1CEST,M3.5.0,M10.5.0/3",
                "place":"Padova","has_loc":true,"lat":45.4064,"lon":11.8768,"bright":60,"night_from":23,"night_to":7,
                "info_auto":true,"led_on":false,"led_night":true},
         "heap":87000,"uptime_s":3600}
    """.trimIndent()

    @Test fun status() {
        val s = WireParser.status(status, 42L)
        assertEquals(Mood.HAPPY, s.mood)
        assertEquals(MoodMode.TIMED, s.moodMode)
        assertEquals(72, s.needs.energy)
        assertEquals(12, s.needs.play)
        assertEquals(LifeStage.YOUNG, s.life.stage)
        assertEquals(90, s.life.traits.curiosity)
        assertEquals(NetState.CONNECTED, s.network.state)
        assertEquals("luna", s.network.host)
        assertEquals(WeatherKind.RAIN, s.weather?.kind)
        assertEquals(Animal.FOX, s.config.animal)
        assertEquals(DisplayLanguage.EN, s.config.displayLanguage)
        assertEquals(0xFF8800, s.config.color)
        assertEquals(GeoPoint(45.4064, 11.8768), s.config.location)
        assertFalse(s.config.ledOn)
        assertEquals(12L, s.presence.ble.seenSecondsAgo)
        assertNull(s.presence.wifiPhone.ip)
        assertEquals(42L, s.receivedAtMillis)
        assertEquals(io.github.fpellizz.f1d0.core.model.PetSex.FEMALE, s.config.sex)
    }

    @Test fun statusOfOldFirmwareWithMissingFields() {
        val s = WireParser.status("""{"mood":"weird","pet":{"traits":[1]},"weather":{"valid":false,"age_s":-1}}""", 0)
        assertEquals(Mood.IDLE, s.mood)
        assertNull(s.weather)
        assertEquals(1, s.life.traits.liveliness)
        assertNull(s.network.ip)
    }

    @Test fun diaryAndScanAndNetworks() {
        val d = WireParser.diary("""[{"t":1765000000,"e":"Ciao"},{"t":0,"e":"Senza ora"}]""")
        assertEquals(1765000000L, d[0].epochSeconds)
        assertNull(d[1].epochSeconds)
        val sc = WireParser.scan("""[{"ssid":"Casa","rssi":-50,"ch":6,"open":false},{"ssid":"","rssi":-90,"ch":1,"open":true}]""")
        assertEquals(1, sc.size)
        val n = WireParser.networks("""{"saved":[{"ssid":"Casa","active":true}],"max":6}""")
        assertTrue(n.saved.single().active)
    }

    @Test fun friends() {
        val f = WireParser.friends(
            """{"id":"1A2B3C4D","max":4,"list":[{"id":"5e6f7a8b","name":"Figaro","friend":true,"near":true,"rssi":-60,"seen_s":2,"side":"r"},
               {"id":"00000001","name":"X","friend":false,"near":false,"rssi":-90,"seen_s":100,"side":""}]}""",
        )
        assertEquals("1a2b3c4d", f.ownId.hex)
        assertEquals(FriendSide.RIGHT, f.list[0].side)
        assertNull(f.list[1].side)
    }

    @Test fun otaVersionNotify() {
        val o = WireParser.ota("""{"state":"confirm","progress":100,"version":"v0.18.0","msg":"","confirm_s":27,"current":"v0.17.1","running":"ota_0"}""")
        assertEquals(OtaPhase.CONFIRM, o.phase)
        assertNull(o.message)
        assertEquals(27, o.confirmSecondsLeft)
        val v = WireParser.version("""{"version":"v0.18.0","flash_mb":8,"img":"8MB","heap_min":65000,"ip":"","ssid":"","rejoins":2}""")
        assertNull(v.ip)
        assertEquals(2L, v.rejoins)
        val c = WireParser.notifyCounters(WireParser.notifyDto("""{"token":"","mail":1,"message":2,"call":3,"ringing":true}"""))
        assertFalse(c.tokenSet)
        assertTrue(c.ringing)
        assertTrue(WireParser.ok("""{"ok":true,"restart":true}""").restart)
    }

    @Test fun errors() {
        assertTrue(BoardHttp.mapError(400, "dorme") is F1d0Error.Asleep)
        assertTrue(BoardHttp.mapError(403, "bad app token") is F1d0Error.NotAuthorized)
        assertTrue(BoardHttp.mapError(302, "") is F1d0Error.Unsupported)
        assertTrue(BoardHttp.mapError(400, "aggiornamento già in corso") is F1d0Error.Busy)
        val r = BoardHttp.mapError(404, "amico non qui vicino")
        assertTrue(r is F1d0Error.Rejected && r.boardMessage == "amico non qui vicino")
    }

    @Test fun lanOnly() {
        listOf("luna.local", "192.168.4.1", "10.0.0.2", "172.16.5.5", "169.254.1.1", "fd00::1", "100.64.0.1")
            .forEach { assertTrue(it, LanOnlyInterceptor.isLanHost(it)) }
        listOf("8.8.8.8", "example.com", "api.github.com", "172.32.0.1")
            .forEach { assertFalse(it, LanOnlyInterceptor.isLanHost(it)) }
    }

    @Test fun configForm() {
        val f = RealPetRepository.configForm(
            ConfigUpdate(name = "Luna Blu", color = 0x0A0B0C, location = GeoPoint(45.4, 11.87), ledOn = false, nightFrom = 25),
        )
        assertEquals("Luna Blu", f["name"])
        assertEquals("0a0b0c", f["color"])
        assertEquals("45.4000", f["lat"])
        assertEquals("0", f["led_on"])
        assertEquals("1", f["night_from"])
        assertEquals("", RealPetRepository.configForm(ConfigUpdate(clearLocation = true))["lat"])
        assertEquals("m", RealPetRepository.configForm(ConfigUpdate(sex = io.github.fpellizz.f1d0.core.model.PetSex.MALE))["sex"])
        assertEquals("", RealPetRepository.configForm(ConfigUpdate(sex = io.github.fpellizz.f1d0.core.model.PetSex.UNSET))["sex"])
        try {
            RealPetRepository.configForm(ConfigUpdate(name = "Lunà"))
            throw AssertionError("accented name accepted")
        } catch (e: F1d0Error.InvalidInput) {
            assertEquals("name", e.field)
        }
    }
}
