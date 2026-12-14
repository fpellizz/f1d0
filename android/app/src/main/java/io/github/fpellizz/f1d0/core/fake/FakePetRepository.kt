package io.github.fpellizz.f1d0.core.fake

import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.ConfigUpdate
import io.github.fpellizz.f1d0.core.model.DiaryEntry
import io.github.fpellizz.f1d0.core.model.F1d0Error
import io.github.fpellizz.f1d0.core.model.FirmwareImage
import io.github.fpellizz.f1d0.core.model.FirmwareRelease
import io.github.fpellizz.f1d0.core.model.FriendId
import io.github.fpellizz.f1d0.core.model.FriendSide
import io.github.fpellizz.f1d0.core.model.FriendsInfo
import io.github.fpellizz.f1d0.core.model.LifeStage
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.MoodDuration
import io.github.fpellizz.f1d0.core.model.MoodMode
import io.github.fpellizz.f1d0.core.model.NotificationCounters
import io.github.fpellizz.f1d0.core.model.NotifyEvent
import io.github.fpellizz.f1d0.core.model.NotifyType
import io.github.fpellizz.f1d0.core.model.OtaPhase
import io.github.fpellizz.f1d0.core.model.OtaState
import io.github.fpellizz.f1d0.core.model.PetAction
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.PetProbe
import io.github.fpellizz.f1d0.core.model.PetState
import io.github.fpellizz.f1d0.core.model.PetStatus
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.core.model.SavedNetwork
import io.github.fpellizz.f1d0.core.model.SavedNetworks
import io.github.fpellizz.f1d0.core.model.VersionInfo
import io.github.fpellizz.f1d0.core.model.WifiJoinResult
import io.github.fpellizz.f1d0.core.model.WifiNetwork
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.update
import kotlin.math.max
import kotlin.math.min

/**
 * In-memory [PetRepository] with Luna (cat) and Figaro (dog). Actions change the state the way
 * the firmware does (roughly), with a small latency, so screens can be developed and previewed
 * without a board. [unreachable] simulates a board that stopped answering (ux.md §4).
 */
class FakePetRepository(
    private val latencyMillis: Long = 250,
    private val clock: () -> Long = System::currentTimeMillis,
) : PetRepository {

    private class Board(
        val status: PetStatus,
        val diary: List<DiaryEntry>,
        val friends: FriendsInfo,
        val saved: SavedNetworks,
        val counters: NotificationCounters,
        val ota: OtaState,
        val lastContact: Long?,
    )

    private val boards = MutableStateFlow(
        mapOf(
            FakeData.LUNA_ID to board(FakeData.LUNA_ID, FakeData.lunaStatus(clock()), FakeData.lunaDiary),
            FakeData.FIGARO_ID to board(FakeData.FIGARO_ID, FakeData.figaroStatus(clock()), FakeData.figaroDiary),
        ),
    )

    /** Pets that do not answer (toggle from a debug menu or a preview). */
    val unreachable = MutableStateFlow<Set<PetId>>(emptySet())

    private fun board(id: PetId, s: PetStatus, diary: List<DiaryEntry>) = Board(
        status = s, diary = diary,
        friends = FriendsInfo(io.github.fpellizz.f1d0.core.model.FriendId(id.value), 4, FakeData.friendsOf(id)),
        saved = FakeData.saved,
        counters = NotificationCounters(tokenSet = true, mail = 12, message = 40, call = 3, ringing = false),
        ota = OtaState(OtaPhase.IDLE, 0, null, null, 0, "v0.18.0", "ota_0"),
        lastContact = clock(),
    )

    // ---- helpers ----

    private suspend fun <T> call(petId: PetId, block: (Board) -> Pair<Board, T>): Result<T> {
        delay(latencyMillis)
        if (petId in unreachable.value) return Result.failure(F1d0Error.Unreachable())
        val current = boards.value[petId] ?: return Result.failure(F1d0Error.UnknownPet(petId))
        return runCatching {
            val (next, value) = block(current)
            boards.update { it + (petId to Board(next.status.copy(receivedAtMillis = clock()), next.diary, next.friends, next.saved, next.counters, next.ota, clock())) }
            value
        }
    }

    private fun Board.with(status: PetStatus = this.status, diary: List<DiaryEntry> = this.diary, friends: FriendsInfo = this.friends,
                           saved: SavedNetworks = this.saved, counters: NotificationCounters = this.counters, ota: OtaState = this.ota) =
        Board(status, diary, friends, saved, counters, ota, lastContact)

    private fun PetStatus.needs(energy: Int = 0, affection: Int = 0, play: Int = 0) = copy(
        needs = needs.copy(
            energy = (needs.energy + energy).coerceIn(0, 100),
            affection = (needs.affection + affection).coerceIn(0, 100),
            play = (needs.play + play).coerceIn(0, 100),
        ),
    )

    private fun requireAwake(b: Board) {
        if (b.status.asleep) throw F1d0Error.Asleep()
    }

    // ---- live state ----

    override fun state(petId: PetId): Flow<PetState> = boards.map { it[petId] }.distinctUntilChanged().map { b ->
        val down = petId in unreachable.value
        PetState(
            petId = petId,
            status = b?.status,
            reachability = when {
                b == null -> Reachability.UNKNOWN
                down -> Reachability.UNREACHABLE
                else -> Reachability.REACHABLE
            },
            lastContactMillis = b?.lastContact,
            lastError = if (down) F1d0Error.Unreachable() else null,
        )
    }

    override suspend fun refresh(petId: PetId): Result<PetStatus> = call(petId) { b -> b to b.status }

    // ---- actions ----

    override suspend fun perform(petId: PetId, action: PetAction): Result<Unit> = call(petId) { b ->
        val s = b.status
        val next = when (action) {
            PetAction.Cuddle -> s.copy(mood = Mood.LOVE, asleep = false, memories = s.memories.copy(pets = s.memories.pets + 1)).needs(affection = 8)
            PetAction.Play -> {
                requireAwake(b)
                s.copy(mood = Mood.HAPPY, memories = s.memories.copy(plays = s.memories.plays + 1)).needs(energy = -5, play = 12)
            }
            is PetAction.PlayScene -> {
                requireAwake(b)
                if (s.isManualMood) throw F1d0Error.Busy("mood forced")
                s.copy(scene = action.scene)
            }
            PetAction.Surprise -> {
                requireAwake(b)
                s.copy(scene = io.github.fpellizz.f1d0.core.model.Scene.entries.random())
            }
            PetAction.ShowStats, PetAction.ShowQr, PetAction.ShowClock, PetAction.Find -> s
        }
        b.with(status = next) to Unit
    }

    override suspend fun setMood(petId: PetId, mood: Mood?, duration: MoodDuration): Result<Unit> = call(petId) { b ->
        val s = b.status
        val next = if (mood == null) {
            s.copy(moodMode = MoodMode.AUTO)
        } else {
            s.copy(mood = mood, moodMode = if (duration == MoodDuration.UNTIL_AUTO) MoodMode.UNTIL_AUTO else MoodMode.TIMED)
        }
        b.with(status = next) to Unit
    }

    // ---- memories ----

    override suspend fun diary(petId: PetId): Result<List<DiaryEntry>> = call(petId) { b -> b to b.diary }

    // ---- settings ----

    override suspend fun updateConfig(petId: PetId, update: ConfigUpdate): Result<Unit> = call(petId) { b ->
        update.name?.let { n ->
            if (n.any { it.code !in 0x20..0x7E }) throw F1d0Error.InvalidInput("name", "ASCII only")
        }
        val c = b.status.config
        val color = update.color?.let { brighten(it) }
        val name = update.name?.take(23)?.ifBlank { "F1d0" }
        val next = c.copy(
            name = name ?: c.name,
            animal = update.animal ?: c.animal,
            displayLanguage = update.displayLanguage ?: c.displayLanguage,
            color = color ?: c.color,
            timezone = update.timezone ?: c.timezone,
            place = update.place ?: c.place,
            location = if (update.clearLocation) null else update.location ?: c.location,
            brightness = update.brightness?.coerceIn(5, 100) ?: c.brightness,
            nightFrom = update.nightFrom?.mod(24) ?: c.nightFrom,
            nightTo = update.nightTo?.mod(24) ?: c.nightTo,
            infoAuto = update.infoAuto ?: c.infoAuto,
            ledOn = update.ledOn ?: c.ledOn,
            ledNight = update.ledNight ?: c.ledNight,
            sex = update.sex ?: c.sex,
        )
        val host = name?.let { hostOf(it) } ?: b.status.network.host
        b.with(status = b.status.copy(config = next, network = b.status.network.copy(host = host))) to Unit
    }

    override suspend fun joinWifi(petId: PetId, ssid: String, password: String?, open: Boolean): Result<WifiJoinResult> = call(petId) { b ->
        val known = b.saved.saved.any { it.ssid == ssid }
        if (!open && password.isNullOrEmpty() && !known) throw F1d0Error.Rejected(400, "password richiesta")
        val changed = ssid != b.status.config.ssid
        val saved = (listOf(SavedNetwork(ssid, true)) + b.saved.saved.filter { it.ssid != ssid }.map { it.copy(active = false) }).take(b.saved.max)
        b.with(status = b.status.copy(config = b.status.config.copy(ssid = ssid)), saved = b.saved.copy(saved = saved)) to WifiJoinResult(restarting = changed || password != null)
    }

    override suspend fun scanWifi(petId: PetId): Result<List<WifiNetwork>> {
        delay(1_500)
        return call(petId) { b -> b to FakeData.scan }
    }

    override suspend fun savedNetworks(petId: PetId): Result<SavedNetworks> = call(petId) { b -> b to b.saved }

    override suspend fun forgetNetwork(petId: PetId, ssid: String): Result<Unit> = call(petId) { b ->
        val n = b.saved.saved.firstOrNull { it.ssid == ssid } ?: throw F1d0Error.Rejected(404, "rete non salvata")
        if (n.active) throw F1d0Error.Rejected(400, "rete in uso: collegati prima a un'altra")
        b.with(saved = b.saved.copy(saved = b.saved.saved - n)) to Unit
    }

    // ---- friends ----

    override suspend fun friends(petId: PetId): Result<FriendsInfo> = call(petId) { b -> b to b.friends }

    private fun Board.editFriend(id: FriendId, edit: (io.github.fpellizz.f1d0.core.model.Friend) -> io.github.fpellizz.f1d0.core.model.Friend): Board {
        if (friends.list.none { it.id == id }) throw F1d0Error.Rejected(404, "F1d0 non piu' nei paraggi")
        return with(friends = friends.copy(list = friends.list.map { if (it.id == id) edit(it) else it }))
    }

    override suspend fun addFriend(petId: PetId, friend: FriendId) = call(petId) { b ->
        if (b.friends.list.count { it.isFriend } >= b.friends.maxFriends) throw F1d0Error.Rejected(400, "troppi amici")
        b.editFriend(friend) { it.copy(isFriend = true) } to Unit
    }

    override suspend fun removeFriend(petId: PetId, friend: FriendId) = call(petId) { b ->
        b.editFriend(friend) { it.copy(isFriend = false, side = null) } to Unit
    }

    override suspend fun setFriendSide(petId: PetId, friend: FriendId, side: FriendSide) = call(petId) { b ->
        b.editFriend(friend) { it.copy(side = side) } to Unit
    }

    override suspend fun throwBall(petId: PetId, friend: FriendId) = call(petId) { b ->
        requireAwake(b)
        if (b.friends.list.none { it.id == friend && it.near }) throw F1d0Error.Rejected(404, "amico non qui vicino")
        b.with(status = b.status.copy(mood = Mood.HAPPY).needs(play = 10)) to Unit
    }

    // ---- this phone ----

    override suspend fun openBlePairingWindow(petId: PetId) = call(petId) { b ->
        val p = b.status.presence
        b.with(status = b.status.copy(presence = p.copy(ble = p.ble.copy(pairingWindowOpen = true)))) to Unit
    }

    override suspend fun forgetBlePhones(petId: PetId) = call(petId) { b ->
        val p = b.status.presence
        b.with(status = b.status.copy(presence = p.copy(ble = p.ble.copy(bondedCount = 0, near = false)))) to Unit
    }

    override suspend fun registerThisPhoneOnWifi(petId: PetId) = call(petId) { b ->
        val p = b.status.presence
        b.with(status = b.status.copy(presence = p.copy(wifiPhone = p.wifiPhone.copy(configured = true, near = true, ip = "192.168.1.30")))) to Unit
    }

    override suspend fun forgetPhoneOnWifi(petId: PetId) = call(petId) { b ->
        val p = b.status.presence
        b.with(status = b.status.copy(presence = p.copy(wifiPhone = p.wifiPhone.copy(configured = false, near = false, ip = null)))) to Unit
    }

    // ---- notifications ----

    override suspend fun notificationCounters(petId: PetId) = call(petId) { b -> b to b.counters }

    override suspend fun sendNotification(petId: PetId, event: NotifyEvent) = call(petId) { b ->
        val c = b.counters
        val next = when (event.type) {
            NotifyType.MAIL -> c.copy(mail = c.mail + 1)
            NotifyType.MESSAGE -> c.copy(message = c.message + 1)
            NotifyType.CALL -> c.copy(call = c.call + 1, ringing = true)
            NotifyType.CALL_END -> c.copy(ringing = false)
        }
        b.with(counters = next) to Unit
    }

    override suspend fun renewNotifyToken(petId: PetId) = call(petId) { b -> b.with(counters = b.counters.copy(tokenSet = true)) to Unit }

    override suspend fun clearNotifyToken(petId: PetId) = call(petId) { b -> b.with(counters = b.counters.copy(tokenSet = false)) to Unit }

    // ---- info / update ----

    override suspend fun version(petId: PetId): Result<VersionInfo> = call(petId) { b -> b to FakeData.version(b.status) }

    override fun otaState(petId: PetId): Flow<OtaState> = boards.map { it[petId]?.ota }.distinctUntilChanged().map {
        it ?: OtaState(OtaPhase.IDLE, 0, null, null, 0, "?", "?")
    }

    private fun setOta(petId: PetId, ota: OtaState) = boards.update { m ->
        val b = m[petId] ?: return@update m
        m + (petId to b.with(ota = ota))
    }

    override suspend fun uploadFirmware(petId: PetId, image: FirmwareImage, onProgress: (Float) -> Unit): Result<OtaState> {
        if (petId in unreachable.value) return Result.failure(F1d0Error.Unreachable())
        val current = boards.value[petId]?.ota ?: return Result.failure(F1d0Error.UnknownPet(petId))
        for (p in 0..100 step 5) {
            setOta(petId, current.copy(phase = OtaPhase.RECEIVING, progress = p))
            onProgress(p / 100f)
            delay(100)
        }
        val done = current.copy(phase = OtaPhase.CONFIRM, progress = 100, version = "v0.18.1", confirmSecondsLeft = 30)
        setOta(petId, done)
        return Result.success(done)
    }

    override suspend fun installFirmwareFromGitHub(petId: PetId, tag: String): Result<OtaState> {
        if (!Regex("""^v\d+\.\d+\.\d+$""").matches(tag)) return Result.failure(F1d0Error.Rejected(400, "versione non valida"))
        if (petId in unreachable.value) return Result.failure(F1d0Error.Unreachable())
        val current = boards.value[petId]?.ota ?: return Result.failure(F1d0Error.UnknownPet(petId))
        val st = current.copy(phase = OtaPhase.DOWNLOADING, progress = 0, version = tag)
        setOta(petId, st)
        return Result.success(st)
    }

    override suspend fun latestFirmwareRelease(): Result<FirmwareRelease> {
        delay(latencyMillis)
        return Result.success(FirmwareRelease("v0.18.1", "F1d0 v0.18.1", clock() - 86_400_000, "Fix e nuove scene"))
    }

    // ---- onboarding ----

    override suspend fun probe(address: String): Result<PetProbe> {
        delay(latencyMillis * 2)
        val a = address.lowercase().removeSuffix(".local").removePrefix("http://").trimEnd('/')
        val b = boards.value.values.firstOrNull { it.status.network.host == a || it.status.network.ip == a }
            ?: return Result.failure(F1d0Error.Unreachable())
        val s = b.status
        return Result.success(
            PetProbe(
                id = PetId(b.friends.ownId.hex), name = s.config.name, animal = s.config.animal, color = s.config.color,
                host = s.network.host, ip = s.network.ip, ageDays = s.life.ageDays, stage = s.life.stage, firmwareVersion = "v0.18.0",
            ),
        )
    }

    /** Ticks the needs down like `mind.c` does, for demos (call from a debug coroutine). */
    fun driftNeeds() = boards.update { m ->
        m.mapValues { (_, b) -> b.with(status = b.status.needs(energy = -1, affection = -1, play = -1)) }
    }

    companion object {
        /** Same rule as `config_post` in web.c: max channel below 0x90 is scaled up to 0x90. */
        fun brighten(rgb: Int): Int {
            var r = rgb shr 16 and 0xFF
            var g = rgb shr 8 and 0xFF
            var b = rgb and 0xFF
            val mx = max(r, max(g, b))
            if (mx < 0x90) {
                r = if (mx > 0) r * 0x90 / mx else 0x90
                g = if (mx > 0) g * 0x90 / mx else 0x90
                b = if (mx > 0) b * 0x90 / mx else 0x90
            }
            return (r shl 16) or (g shl 8) or b
        }

        /** mDNS host from the pet name (`net_set_hostname`): lower case, non-alnum → '-'. */
        fun hostOf(name: String): String {
            val h = name.lowercase().map { if (it in 'a'..'z' || it in '0'..'9') it else '-' }.joinToString("")
                .trim('-').replace(Regex("-+"), "-")
            return h.take(min(h.length, 31)).ifEmpty { "f1d0" }
        }
    }
}
