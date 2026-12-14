package io.github.fpellizz.f1d0.data.http

import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.BlePresence
import io.github.fpellizz.f1d0.core.model.DiaryEntry
import io.github.fpellizz.f1d0.core.model.DisplayLanguage
import io.github.fpellizz.f1d0.core.model.Friend
import io.github.fpellizz.f1d0.core.model.FriendId
import io.github.fpellizz.f1d0.core.model.FriendSide
import io.github.fpellizz.f1d0.core.model.FriendsInfo
import io.github.fpellizz.f1d0.core.model.GeoPoint
import io.github.fpellizz.f1d0.core.model.LifeStage
import io.github.fpellizz.f1d0.core.model.MemoryCounters
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.MoodMode
import io.github.fpellizz.f1d0.core.model.Needs
import io.github.fpellizz.f1d0.core.model.NetState
import io.github.fpellizz.f1d0.core.model.NetworkStatus
import io.github.fpellizz.f1d0.core.model.NotificationCounters
import io.github.fpellizz.f1d0.core.model.OtaPhase
import io.github.fpellizz.f1d0.core.model.OtaState
import io.github.fpellizz.f1d0.core.model.PetConfig
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.PetLife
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
import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json

/*
 * Wire format of firmware/main/web.c. Every field has a default: older firmware lacks some of
 * them and the board must never crash the app. Mapping to the domain models lives below.
 */

internal val WireJson = Json {
    ignoreUnknownKeys = true
    isLenient = true
    coerceInputValues = true
    explicitNulls = false
}

@Serializable
internal data class StatusDto(
    val mood: String = "idle",
    val asleep: Boolean = false,
    val manual: Boolean = false,
    val time: String = "",
    val net: NetDto = NetDto(),
    val weather: WeatherDto = WeatherDto(),
    val ble: BleDto = BleDto(),
    val wphone: WPhoneDto = WPhoneDto(),
    val pet: PetDto = PetDto(),
    val app: AppDto = AppDto(),
    val cfg: CfgDto = CfgDto(),
    val heap: Int = 0,
    @SerialName("uptime_s") val uptimeS: Long = 0,
)

@Serializable
internal data class NetDto(
    val state: Int = 0,
    val ip: String = "",
    val host: String = "",
    val rssi: Int = 0,
    val ap: Boolean = false,
    val reason: Int = 0,
    val why: String = "",
)

@Serializable
internal data class WeatherDto(
    val valid: Boolean = false,
    val temp: Double = 0.0,
    val code: Int = 0,
    val label: String = "",
    @SerialName("age_s") val ageS: Long = -1,
)

@Serializable
internal data class BleDto(
    val near: Boolean = false,
    val rssi: Int = 0,
    val bonded: Int = 0,
    val pairing: Boolean = false,
    @SerialName("seen_s") val seenS: Long = -1,
)

@Serializable
internal data class WPhoneDto(val set: Boolean = false, val near: Boolean = false, val ip: String = "")

@Serializable
internal data class PetDto(
    val energy: Double = 0.0,
    val affection: Double = 0.0,
    @SerialName("fun") val play: Double = 0.0,
    @SerialName("age_d") val ageD: Int = 0,
    val napping: Boolean = false,
    val stage: String = "",
    val character: String = "",
    val traits: List<Int> = emptyList(),
    val born: Long = 0,
    val pets: Long = 0,
    val plays: Long = 0,
    val flies: Long = 0,
    val farts: Long = 0,
    val arrivals: Long = 0,
    @SerialName("longest_away_s") val longestAwayS: Long = 0,
)

@Serializable
internal data class AppDto(val n: Int = 0, val qr: Boolean = false)

@Serializable
internal data class CfgDto(
    val name: String = "F1d0",
    val animal: String = "cat",
    val sex: String = "",
    val lang: String = "it",
    val color: String = "b15cff",
    val ssid: String = "",
    val tz: String = "",
    val place: String = "",
    @SerialName("has_loc") val hasLoc: Boolean = false,
    val lat: Double = 0.0,
    val lon: Double = 0.0,
    val bright: Int = 100,
    @SerialName("night_from") val nightFrom: Int = 23,
    @SerialName("night_to") val nightTo: Int = 7,
    @SerialName("info_auto") val infoAuto: Boolean = true,
    @SerialName("led_on") val ledOn: Boolean = true,
    @SerialName("led_night") val ledNight: Boolean = false,
)

@Serializable
internal data class DiaryDto(val t: Long = 0, val e: String = "")

@Serializable
internal data class ScanDto(val ssid: String = "", val rssi: Int = 0, val ch: Int = 0, val open: Boolean = false)

@Serializable
internal data class NetworksDto(val saved: List<SavedDto> = emptyList(), val max: Int = 6)

@Serializable
internal data class SavedDto(val ssid: String = "", val active: Boolean = false)

@Serializable
internal data class FriendsDto(val id: String = "", val max: Int = 4, val list: List<FriendDto> = emptyList())

@Serializable
internal data class FriendDto(
    val id: String = "",
    val name: String = "",
    val friend: Boolean = false,
    val near: Boolean = false,
    val rssi: Int = 0,
    @SerialName("seen_s") val seenS: Long = 0,
    val side: String = "",
)

@Serializable
internal data class VersionDto(
    val version: String = "",
    val project: String = "",
    val idf: String = "",
    val built: String = "",
    val chip: String = "",
    val rev: String = "",
    @SerialName("flash_mb") val flashMb: Int = 0,
    val img: String = "",
    val mac: String = "",
    val reset: String = "",
    val heap: Int = 0,
    @SerialName("heap_min") val heapMin: Int = 0,
    @SerialName("uptime_s") val uptimeS: Long = 0,
    val rssi: Int = 0,
    val ip: String = "",
    val ssid: String = "",
    val rejoins: Long = 0,
)

@Serializable
internal data class NotifyDto(
    val token: String = "",
    val mail: Long = 0,
    val message: Long = 0,
    val call: Long = 0,
    val ringing: Boolean = false,
)

@Serializable
internal data class OtaDto(
    val state: String = "idle",
    val progress: Int = 0,
    val version: String? = null,
    val msg: String? = null,
    @SerialName("confirm_s") val confirmS: Int = 0,
    val current: String = "",
    val running: String = "",
)

@Serializable
internal data class OkDto(val ok: Boolean = false, val restart: Boolean = false)

/** Parsers of the board's JSON (pure, unit-tested). */
internal object WireParser {
    fun status(json: String, nowMillis: Long): PetStatus = WireJson.decodeFromString<StatusDto>(json).toDomain(nowMillis)
    fun statusDto(json: String): StatusDto = WireJson.decodeFromString(json)
    fun diary(json: String): List<DiaryEntry> = WireJson.decodeFromString<List<DiaryDto>>(json).map {
        DiaryEntry(it.t.takeIf { t -> t > 0 }, it.e)
    }
    fun scan(json: String): List<WifiNetwork> = WireJson.decodeFromString<List<ScanDto>>(json)
        .filter { it.ssid.isNotEmpty() }
        .map { WifiNetwork(it.ssid, it.rssi, it.ch, it.open) }
    fun networks(json: String): SavedNetworks = WireJson.decodeFromString<NetworksDto>(json).let { d ->
        SavedNetworks(d.saved.map { SavedNetwork(it.ssid, it.active) }, d.max)
    }
    fun friends(json: String): FriendsInfo = WireJson.decodeFromString<FriendsDto>(json).let { d ->
        FriendsInfo(
            FriendId(d.id.lowercase()), d.max,
            d.list.map {
                Friend(FriendId(it.id.lowercase()), it.name, it.friend, it.near, it.rssi, it.seenS, FriendSide.fromWire(it.side))
            },
        )
    }
    fun version(json: String): VersionInfo = WireJson.decodeFromString<VersionDto>(json).let { d ->
        VersionInfo(
            version = d.version, project = d.project, idf = d.idf, built = d.built, chip = d.chip,
            chipRevision = d.rev, flashMb = d.flashMb, imageFlash = d.img, mac = d.mac, resetReason = d.reset,
            freeHeapBytes = d.heap, minFreeHeapBytes = d.heapMin, uptimeSeconds = d.uptimeS, rssi = d.rssi,
            ip = d.ip.ifEmpty { null }, ssid = d.ssid.ifEmpty { null }, rejoins = d.rejoins,
        )
    }
    fun notifyDto(json: String): NotifyDto = WireJson.decodeFromString(json)
    fun notifyCounters(d: NotifyDto) = NotificationCounters(d.token.isNotEmpty(), d.mail, d.message, d.call, d.ringing)
    fun ota(json: String): OtaState = WireJson.decodeFromString<OtaDto>(json).let { d ->
        OtaState(
            OtaPhase.fromWire(d.state), d.progress.coerceIn(0, 100), d.version?.ifEmpty { null }, d.msg?.ifEmpty { null },
            d.confirmS, d.current, d.running,
        )
    }
    fun ok(json: String): OkDto = runCatching { WireJson.decodeFromString<OkDto>(json) }.getOrDefault(OkDto(ok = true))
}

internal fun parseColor(hex: String, fallback: Int = 0xB15CFF): Int =
    hex.removePrefix("#").toIntOrNull(16)?.and(0xFFFFFF) ?: fallback

internal fun StatusDto.toDomain(nowMillis: Long): PetStatus {
    val t = pet.traits + List((4 - pet.traits.size).coerceAtLeast(0)) { 50 }
    val ip = net.ip.takeIf { it.isNotEmpty() && it != "0.0.0.0" }
    return PetStatus(
        mood = Mood.fromId(mood),
        // HTTP only says "manual": timed or until-auto is unknown, TIMED is the closest guess
        moodMode = if (manual) MoodMode.TIMED else MoodMode.AUTO,
        asleep = asleep,
        napping = pet.napping,
        scene = null,
        needs = Needs(pet.energy.pct(), pet.affection.pct(), pet.play.pct()),
        life = PetLife(
            ageDays = pet.ageD,
            stage = LifeStage.fromWire(pet.stage),
            bornEpochSeconds = pet.born.takeIf { it > 0 },
            characterText = pet.character,
            traits = Traits(t[0], t[1], t[2], t[3]),
        ),
        memories = MemoryCounters(pet.pets, pet.plays, pet.flies, pet.farts, pet.arrivals, pet.longestAwayS),
        presence = Presence(
            BlePresence(ble.near, ble.rssi, ble.bonded, ble.pairing, ble.seenS.takeIf { it >= 0 }),
            WifiPhonePresence(wphone.set, wphone.near, wphone.ip.ifEmpty { null }),
        ),
        network = NetworkStatus(
            NetState.fromWire(net.state), ip, net.host.ifEmpty { null }, net.rssi, net.ap, net.reason, net.why,
        ),
        weather = if (weather.valid) Weather(weather.temp, weather.code, WeatherKind.fromWire(weather.label), weather.ageS) else null,
        config = PetConfig(
            name = cfg.name,
            animal = Animal.fromId(cfg.animal),
            displayLanguage = DisplayLanguage.fromId(cfg.lang),
            color = parseColor(cfg.color),
            ssid = cfg.ssid,
            timezone = cfg.tz,
            place = cfg.place,
            location = if (cfg.hasLoc) GeoPoint(cfg.lat, cfg.lon) else null,
            brightness = cfg.bright,
            nightFrom = cfg.nightFrom,
            nightTo = cfg.nightTo,
            infoAuto = cfg.infoAuto,
            ledOn = cfg.ledOn,
            ledNight = cfg.ledNight,
            sex = PetSex.fromId(cfg.sex),
        ),
        boardTime = time.ifEmpty { null },
        freeHeapBytes = heap,
        uptimeSeconds = uptimeS,
        receivedAtMillis = nowMillis,
        source = TransportKind.HTTP,
    )
}

private fun Double.pct(): Int = kotlin.math.round(this).toInt().coerceIn(0, 100)
