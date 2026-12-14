package io.github.fpellizz.f1d0.core.model

/*
 * Domain models. They mirror the JSON of firmware/main/web.c but are NOT the wire format:
 * the data layer maps DTOs to these (Italian wire strings become enums, 0/-1 become null, …).
 * UI code only sees these types.
 */

/** A pet paired with this phone (stored by [io.github.fpellizz.f1d0.core.PairedPetStore]). */
data class PairedPet(
    val id: PetId,
    val name: String,
    val animal: Animal,
    /** 0xRRGGBB, as in `cfg.color`. */
    val color: Int,
    /** mDNS host without `.local` (e.g. `luna`), from the QR `h=` or `/api/status` `net.host`. */
    val host: String?,
    /** Last IPv4 seen (`net.ip` / BLE `INFO.ip`), fallback when mDNS fails. */
    val lastIp: String?,
    /** BLE identity address (QR `a=`, 12 hex without colons), null for HTTP-only pairing. */
    val bleAddress: String? = null,
    /** CompanionDeviceManager association id, null if not associated. */
    val companionAssociationId: Int? = null,
    /** Forward phone notifications to this pet. */
    val notifyEnabled: Boolean = true,
    val order: Int = 0,
    val addedAtMillis: Long = 0,
)

/**
 * Needs, 0–100 (`pet.energy`, `pet.affection`, `pet.fun`).
 * [play] is the "fun / divertimento" need (`fun` is a Kotlin keyword).
 */
data class Needs(val energy: Int, val affection: Int, val play: Int)

/**
 * Character drawn at birth, 0–100 each (`pet.traits`, order of `mind.c`):
 * liveliness (calm↔lively), affection (independent↔affectionate),
 * sleepiness (early bird↔sleepyhead), curiosity (lazy↔curious).
 */
data class Traits(val liveliness: Int, val affection: Int, val sleepiness: Int, val curiosity: Int)

/** Memories counters (`/api/status` `pet.*`). */
data class MemoryCounters(
    val pets: Long,
    val plays: Long,
    val flies: Long,
    val farts: Long,
    val arrivals: Long,
    val longestAwaySeconds: Long,
)

data class PetLife(
    val ageDays: Int,
    val stage: LifeStage,
    /** Birth, epoch seconds; null if unknown (clock never synced). */
    val bornEpochSeconds: Long?,
    /** Short Italian text from the firmware (`pet.character`), translate in the UI if needed. */
    val characterText: String,
    val traits: Traits,
)

data class BlePresence(
    val near: Boolean,
    val rssi: Int,
    val bondedCount: Int,
    val pairingWindowOpen: Boolean,
    /** Seconds since last seen, null if never. */
    val seenSecondsAgo: Long?,
)

data class WifiPhonePresence(val configured: Boolean, val near: Boolean, val ip: String?)

data class Presence(val ble: BlePresence, val wifiPhone: WifiPhonePresence) {
    /** "Ti vede": the board sees this phone by BT or Wi-Fi. */
    val seesPhone: Boolean get() = ble.near || wifiPhone.near
}

data class NetworkStatus(
    val state: NetState,
    val ip: String?,
    /** mDNS host without `.local`. */
    val host: String?,
    val rssi: Int,
    val setupApOn: Boolean,
    val lastDisconnectReason: Int,
    /** Italian text of the last disconnect reason (`net.why`). */
    val lastDisconnectText: String,
)

data class Weather(
    val temperatureC: Double,
    /** WMO code from Open-Meteo. */
    val code: Int,
    val kind: WeatherKind,
    val ageSeconds: Long,
)

/** Settings of a board (`/api/status` `cfg`). Wi-Fi password is never readable. */
data class PetConfig(
    val name: String,
    val animal: Animal,
    val displayLanguage: DisplayLanguage,
    /** 0xRRGGBB. */
    val color: Int,
    val ssid: String,
    /** POSIX TZ string, e.g. `CET-1CEST,M3.5.0,M10.5.0/3`. */
    val timezone: String,
    val place: String,
    /** null when no location is set (`has_loc=false`). */
    val location: GeoPoint?,
    /** 5–100 %. */
    val brightness: Int,
    /** Night from/to hour 0–23; equal = no night. */
    val nightFrom: Int,
    val nightTo: Int,
    /** Show clock/weather on the display every minute. */
    val infoAuto: Boolean,
    val ledOn: Boolean,
    /** LED "breathes" at night. */
    val ledNight: Boolean,
    /** `cfg.sex` (firmware v0.18+); UNSET on older boards. */
    val sex: PetSex = PetSex.UNSET,
)

data class GeoPoint(val lat: Double, val lon: Double)

/**
 * Partial update of [PetConfig] (`POST /api/config`): only non-null fields are sent.
 * Wi-Fi is changed with [io.github.fpellizz.f1d0.core.PetRepository.joinWifi] instead.
 */
data class ConfigUpdate(
    val name: String? = null,
    val animal: Animal? = null,
    val displayLanguage: DisplayLanguage? = null,
    val color: Int? = null,
    val timezone: String? = null,
    val place: String? = null,
    /** Set a location; use [clearLocation] to remove it. */
    val location: GeoPoint? = null,
    val clearLocation: Boolean = false,
    val brightness: Int? = null,
    val nightFrom: Int? = null,
    val nightTo: Int? = null,
    val infoAuto: Boolean? = null,
    val ledOn: Boolean? = null,
    val ledNight: Boolean? = null,
    val sex: PetSex? = null,
)

/** Full state of a board at one moment. */
data class PetStatus(
    val mood: Mood,
    val moodMode: MoodMode,
    val asleep: Boolean,
    val napping: Boolean,
    /** Scene playing now; only known over BLE (`STATUS` byte 3), null over HTTP. */
    val scene: Scene?,
    val needs: Needs,
    val life: PetLife,
    val memories: MemoryCounters,
    val presence: Presence,
    val network: NetworkStatus,
    val weather: Weather?,
    val config: PetConfig,
    /** Board local time `YYYY-MM-DD HH:MM:SS`, null before SNTP. */
    val boardTime: String?,
    val freeHeapBytes: Int,
    val uptimeSeconds: Long,
    /** Phone clock when this snapshot was received. */
    val receivedAtMillis: Long,
    val source: TransportKind,
) {
    val isManualMood: Boolean get() = moodMode != MoodMode.AUTO
}

/** Reachability of a paired pet as seen by the app. */
enum class Reachability { UNKNOWN, REACHABLE, UNREACHABLE }

/**
 * What the UI observes for a pet: last known status (kept when the board stops answering,
 * shown desaturated, ux.md §4) plus reachability.
 */
data class PetState(
    val petId: PetId,
    val status: PetStatus?,
    val reachability: Reachability,
    /** Phone clock of the last successful contact, null if never. */
    val lastContactMillis: Long?,
    val lastError: F1d0Error? = null,
)

/** Diary entry (`/api/diary`, newest first). Text is Italian from the firmware. */
data class DiaryEntry(
    /** Epoch seconds, null when the clock was not synced (`t:0`). */
    val epochSeconds: Long?,
    val text: String,
)

data class Friend(
    val id: FriendId,
    val name: String,
    val isFriend: Boolean,
    val near: Boolean,
    val rssi: Int,
    val seenSecondsAgo: Long,
    val side: FriendSide?,
)

/** `/api/friends`: this board's own id, max friends, friends first then F1d0s nearby. */
data class FriendsInfo(val ownId: FriendId, val maxFriends: Int, val list: List<Friend>)

/** Network found by a scan (`/api/scan`). */
data class WifiNetwork(val ssid: String, val rssi: Int, val channel: Int, val open: Boolean)

data class SavedNetwork(val ssid: String, val active: Boolean)

/** `/api/networks`: saved networks (passwords never leave the board). */
data class SavedNetworks(val saved: List<SavedNetwork>, val max: Int)

/** Result of `/api/config` with Wi-Fi fields: the board restarts when they changed. */
data class WifiJoinResult(val restarting: Boolean)

/** `/api/version`. */
data class VersionInfo(
    val version: String,
    val project: String,
    val idf: String,
    val built: String,
    val chip: String,
    val chipRevision: String,
    val flashMb: Int,
    /** Flash size the image was built for (`img`, e.g. `8MB`). */
    val imageFlash: String,
    val mac: String,
    val resetReason: String,
    val freeHeapBytes: Int,
    val minFreeHeapBytes: Int,
    val uptimeSeconds: Long,
    val rssi: Int,
    val ip: String?,
    val ssid: String?,
    /** Wi-Fi rejoins forced by the health check (`netwatch`). */
    val rejoins: Long,
)

/** `/api/notify` GET. The token is managed by the app and should not be shown in the UI. */
data class NotificationCounters(
    val tokenSet: Boolean,
    val mail: Long,
    val message: Long,
    val call: Long,
    val ringing: Boolean,
)

/** A phone notification to forward. Never contains message text (architettura §5.2). */
data class NotifyEvent(
    val type: NotifyType,
    /** Sender, only if the user enabled it; ASCII-transliterated by the sender side. */
    val from: String? = null,
    /** App label, e.g. "WhatsApp". */
    val app: String? = null,
)

/** `/api/ota` GET. */
data class OtaState(
    val phase: OtaPhase,
    /** 0–100. */
    val progress: Int,
    /** Version being installed, if known. */
    val version: String?,
    /** Italian message from the firmware (errors, hints). */
    val message: String?,
    /** Seconds left to confirm with a long press, 0 otherwise. */
    val confirmSecondsLeft: Int,
    /** Running firmware version and partition (`ota_0`/`ota_1`). */
    val currentVersion: String,
    val runningPartition: String,
)

/** Latest firmware release on GitHub (checked by the phone, the board downloads it). */
data class FirmwareRelease(val tag: String, val name: String, val publishedAtMillis: Long?, val notes: String?)

/** Firmware image picked by the user (SAF): size known up front, streamed on upload. */
class FirmwareImage(val displayName: String, val sizeBytes: Long, val open: () -> java.io.InputStream)

/**
 * What the app learns from a board before pairing it (onboarding "Trovato «Luna»"):
 * filled from `/api/status` (+ `/api/friends` for the id).
 */
data class PetProbe(
    val id: PetId,
    val name: String,
    val animal: Animal,
    val color: Int,
    val host: String?,
    val ip: String?,
    val ageDays: Int,
    val stage: LifeStage,
    val firmwareVersion: String?,
)
