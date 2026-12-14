package io.github.fpellizz.f1d0.core.fake

import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.BlePresence
import io.github.fpellizz.f1d0.core.model.DiaryEntry
import io.github.fpellizz.f1d0.core.model.DisplayLanguage
import io.github.fpellizz.f1d0.core.model.Friend
import io.github.fpellizz.f1d0.core.model.FriendId
import io.github.fpellizz.f1d0.core.model.FriendSide
import io.github.fpellizz.f1d0.core.model.GeoPoint
import io.github.fpellizz.f1d0.core.model.LifeStage
import io.github.fpellizz.f1d0.core.model.MemoryCounters
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.MoodMode
import io.github.fpellizz.f1d0.core.model.Needs
import io.github.fpellizz.f1d0.core.model.NetState
import io.github.fpellizz.f1d0.core.model.NetworkStatus
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetConfig
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.PetLife
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.PetStatus
import io.github.fpellizz.f1d0.core.model.Presence
import io.github.fpellizz.f1d0.core.model.SavedNetwork
import io.github.fpellizz.f1d0.core.model.SavedNetworks
import io.github.fpellizz.f1d0.core.model.Traits
import io.github.fpellizz.f1d0.core.model.TransportKind
import io.github.fpellizz.f1d0.core.model.VersionInfo
import io.github.fpellizz.f1d0.core.model.Weather
import io.github.fpellizz.f1d0.core.model.WeatherKind
import io.github.fpellizz.f1d0.core.model.WifiNetwork
import io.github.fpellizz.f1d0.core.model.WifiPhonePresence

/**
 * Realistic sample data for previews, screenshots and the fake repository.
 * No real SSID / IP / MAC (the repo is public): documentation-style values only.
 */
object FakeData {
    val LUNA_ID = PetId("1a2b3c4d")
    val FIGARO_ID = PetId("5e6f7a8b")

    const val LUNA_COLOR = 0xB15CFF
    const val FIGARO_COLOR = 0xFF8A2B

    private const val NOW_EPOCH = 1_797_000_000L // Dec 2026

    val luna = PairedPet(
        id = LUNA_ID, name = "Luna", animal = Animal.CAT, color = LUNA_COLOR,
        host = "luna", lastIp = "192.168.1.21", bleAddress = "E83DC1000001", order = 0,
    )
    val figaro = PairedPet(
        id = FIGARO_ID, name = "Figaro", animal = Animal.DOG, color = FIGARO_COLOR,
        host = "figaro", lastIp = "192.168.1.20", bleAddress = "E83DC1000002", order = 1,
    )
    val pairedPets = listOf(luna, figaro)

    private fun config(name: String, animal: Animal, color: Int, sex: PetSex) = PetConfig(
        name = name, animal = animal, displayLanguage = DisplayLanguage.IT, color = color,
        ssid = "CasaDemo", timezone = "CET-1CEST,M3.5.0,M10.5.0/3", place = "Treviso",
        location = GeoPoint(45.6669, 12.2430), brightness = 70, nightFrom = 23, nightTo = 7,
        infoAuto = true, ledOn = true, ledNight = false, sex = sex,
    )

    fun lunaStatus(now: Long = System.currentTimeMillis()) = PetStatus(
        mood = Mood.HAPPY, moodMode = MoodMode.AUTO, asleep = false, napping = false, scene = null,
        needs = Needs(energy = 72, affection = 85, play = 48),
        life = PetLife(
            ageDays = 12, stage = LifeStage.YOUNG, bornEpochSeconds = NOW_EPOCH - 12 * 86_400,
            characterText = "indipendente, dormigliona, tranquilla",
            traits = Traits(liveliness = 32, affection = 28, sleepiness = 81, curiosity = 55),
        ),
        memories = MemoryCounters(pets = 214, plays = 96, flies = 31, farts = 7, arrivals = 18, longestAwaySeconds = 46_800),
        presence = Presence(
            ble = BlePresence(near = true, rssi = -61, bondedCount = 1, pairingWindowOpen = false, seenSecondsAgo = 40),
            wifiPhone = WifiPhonePresence(configured = true, near = true, ip = "192.168.1.30"),
        ),
        network = NetworkStatus(NetState.CONNECTED, "192.168.1.21", "luna", -58, false, 0, ""),
        weather = Weather(temperatureC = 6.5, code = 3, kind = WeatherKind.CLOUDY, ageSeconds = 420),
        config = config("Luna", Animal.CAT, LUNA_COLOR, PetSex.FEMALE),
        boardTime = "2026-12-14 16:42:10", freeHeapBytes = 92_000, uptimeSeconds = 187_000,
        receivedAtMillis = now, source = TransportKind.FAKE,
    )

    fun figaroStatus(now: Long = System.currentTimeMillis()) = lunaStatus(now).copy(
        mood = Mood.SLEEPY, needs = Needs(energy = 22, affection = 61, play = 70),
        life = PetLife(
            ageDays = 21, stage = LifeStage.ADULT, bornEpochSeconds = NOW_EPOCH - 21 * 86_400,
            characterText = "vivace, affettuoso, curioso",
            traits = Traits(liveliness = 78, affection = 83, sleepiness = 35, curiosity = 72),
        ),
        memories = MemoryCounters(pets = 402, plays = 188, flies = 64, farts = 15, arrivals = 30, longestAwaySeconds = 30_200),
        network = NetworkStatus(NetState.CONNECTED, "192.168.1.20", "figaro", -66, false, 0, ""),
        config = config("Figaro", Animal.DOG, FIGARO_COLOR, PetSex.MALE),
    )

    val lunaDiary = listOf(
        DiaryEntry(NOW_EPOCH - 600, "Mi hai accarezzato"),
        DiaryEntry(NOW_EPOCH - 3_600, "Ho inseguito un moscerino"),
        DiaryEntry(NOW_EPOCH - 7_200, "Ho giocato a palla con Figaro"),
        DiaryEntry(NOW_EPOCH - 30_000, "Traguardo: 200 carezze!"),
        DiaryEntry(NOW_EPOCH - 50_000, "Ero stanco: pisolino"),
        DiaryEntry(NOW_EPOCH - 86_400, "Sei tornato! (via da 13 h)"),
        DiaryEntry(null, "Oggi compio 1 giorno!"),
    )

    val figaroDiary = listOf(
        DiaryEntry(NOW_EPOCH - 900, "Ho giocato a palla con Luna"),
        DiaryEntry(NOW_EPOCH - 20_000, "Una settimana insieme!"),
        DiaryEntry(NOW_EPOCH - 40_000, "Ho fatto una puzzetta"),
    )

    fun friendsOf(id: PetId): List<Friend> = when (id) {
        LUNA_ID -> listOf(
            Friend(FriendId(FIGARO_ID.value), "Figaro", isFriend = true, near = true, rssi = -54, seenSecondsAgo = 2, side = FriendSide.RIGHT),
            Friend(FriendId("9c0d1e2f"), "Briciola", isFriend = false, near = true, rssi = -79, seenSecondsAgo = 12, side = null),
        )
        else -> listOf(
            Friend(FriendId(LUNA_ID.value), "Luna", isFriend = true, near = true, rssi = -54, seenSecondsAgo = 1, side = FriendSide.LEFT),
        )
    }

    val scan = listOf(
        WifiNetwork("CasaDemo", -48, 6, open = false),
        WifiNetwork("CasaDemo-Ospiti", -63, 11, open = true),
        WifiNetwork("Vicino-5", -82, 1, open = false),
    )

    val saved = SavedNetworks(listOf(SavedNetwork("CasaDemo", true), SavedNetwork("Ufficio-Demo", false)), max = 6)

    fun version(status: PetStatus) = VersionInfo(
        version = "v0.18.0", project = "f1d0", idf = "v6.1.1", built = "Dec 14 2026 10:12:00",
        chip = "esp32c6", chipRevision = "v0.2", flashMb = 8, imageFlash = "8MB",
        mac = "aa:bb:cc:00:00:01", resetReason = "aggiornamento OTA",
        freeHeapBytes = status.freeHeapBytes, minFreeHeapBytes = 41_000, uptimeSeconds = status.uptimeSeconds,
        rssi = status.network.rssi, ip = status.network.ip, ssid = status.config.ssid, rejoins = 0,
    )
}
