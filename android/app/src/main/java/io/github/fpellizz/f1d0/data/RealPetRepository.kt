package io.github.fpellizz.f1d0.data

import io.github.fpellizz.f1d0.ble.BleLink
import io.github.fpellizz.f1d0.ble.BleManager
import io.github.fpellizz.f1d0.ble.BleProtocol
import io.github.fpellizz.f1d0.core.Availability
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.BlePresence
import io.github.fpellizz.f1d0.core.model.ConfigUpdate
import io.github.fpellizz.f1d0.core.model.DiaryEntry
import io.github.fpellizz.f1d0.core.model.DisplayLanguage
import io.github.fpellizz.f1d0.core.model.F1d0Error
import io.github.fpellizz.f1d0.core.model.FirmwareImage
import io.github.fpellizz.f1d0.core.model.FirmwareRelease
import io.github.fpellizz.f1d0.core.model.FriendId
import io.github.fpellizz.f1d0.core.model.FriendSide
import io.github.fpellizz.f1d0.core.model.FriendsInfo
import io.github.fpellizz.f1d0.core.model.LifeStage
import io.github.fpellizz.f1d0.core.model.MemoryCounters
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.MoodDuration
import io.github.fpellizz.f1d0.core.model.MoodMode
import io.github.fpellizz.f1d0.core.model.Needs
import io.github.fpellizz.f1d0.core.model.NetState
import io.github.fpellizz.f1d0.core.model.NetworkStatus
import io.github.fpellizz.f1d0.core.model.NotificationCounters
import io.github.fpellizz.f1d0.core.model.NotifyEvent
import io.github.fpellizz.f1d0.core.model.OtaState
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetAction
import io.github.fpellizz.f1d0.core.model.PetConfig
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.PetLife
import io.github.fpellizz.f1d0.core.model.PetProbe
import io.github.fpellizz.f1d0.core.model.PetState
import io.github.fpellizz.f1d0.core.model.PetStatus
import io.github.fpellizz.f1d0.core.model.Presence
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.core.model.SavedNetworks
import io.github.fpellizz.f1d0.core.model.Traits
import io.github.fpellizz.f1d0.core.model.TransportKind
import io.github.fpellizz.f1d0.core.model.VersionInfo
import io.github.fpellizz.f1d0.core.model.WifiJoinResult
import io.github.fpellizz.f1d0.core.model.WifiNetwork
import io.github.fpellizz.f1d0.core.model.WifiPhonePresence
import io.github.fpellizz.f1d0.data.discovery.PetDiscovery
import io.github.fpellizz.f1d0.data.github.GitHubReleases
import io.github.fpellizz.f1d0.data.github.ReleaseSelector
import io.github.fpellizz.f1d0.data.http.BoardHttp
import io.github.fpellizz.f1d0.data.http.HttpReply
import io.github.fpellizz.f1d0.data.http.HttpTarget
import io.github.fpellizz.f1d0.data.http.WireParser
import io.github.fpellizz.f1d0.data.http.parseColor
import io.github.fpellizz.f1d0.data.store.DataStorePetStore
import io.github.fpellizz.f1d0.data.store.SecretKind
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.onCompletion
import kotlinx.coroutines.flow.onStart
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import java.util.concurrent.ConcurrentHashMap

/**
 * [PetRepository] over HTTP (`web.c`) and BLE (`ble_app.c`), routed as in
 * [io.github.fpellizz.f1d0.core.PetTransport]: notify and quick status BLE first, actions and
 * moods HTTP first with BLE fallback, everything else HTTP only.
 */
class RealPetRepository(
    private val store: DataStorePetStore,
    private val http: BoardHttp,
    private val discovery: PetDiscovery,
    private val ble: BleManager,
    private val github: GitHubReleases,
    private val scope: CoroutineScope,
    private val clock: () -> Long = System::currentTimeMillis,
    /** Called when the user removes a pet (CompanionDeviceManager disassociation). */
    private val onPetRemoved: (PairedPet) -> Unit = {},
) : PetRepository {

    /** Per-board state: serialized HTTP, observed state, poller. */
    private inner class Session(val id: PetId) {
        val mutex = Mutex()
        val state = MutableStateFlow(PetState(id, null, Reachability.UNKNOWN, null))
        var lastFull: PetStatus? = null
        var watchers = 0
        var poller: Job? = null
    }

    private val sessions = ConcurrentHashMap<PetId, Session>()
    private fun session(id: PetId) = sessions.getOrPut(id) { Session(id) }

    init {
        ble.onToken = { id, token ->
            if (store.get(id, SecretKind.APP_TOKEN) != token) store.put(id, SecretKind.APP_TOKEN, token)
        }
        ble.onInfo = { id, info ->
            store.update(id) { p ->
                p.copy(
                    name = info.name.ifEmpty { p.name },
                    animal = Animal.fromId(info.animal),
                    color = parseColor(info.color, p.color),
                    host = info.host.ifEmpty { null } ?: p.host,
                    lastIp = info.ip.takeIf { it.isNotEmpty() && it != "0.0.0.0" } ?: p.lastIp,
                )
            }
        }
        // persistent BLE links for every paired board with an address (notifications need them)
        scope.launch {
            var previous = emptyList<PairedPet>()
            store.pets.collectLatest { list ->
                val ids = list.map { it.id }.toSet()
                ble.retain(ids)
                list.forEach { ble.link(it) }
                previous.filter { it.id !in ids }.forEach { gone ->
                    sessions.remove(gone.id)?.poller?.cancel()
                    store.removeAll(gone.id)
                    onPetRemoved(gone)
                }
                previous = list
            }
        }
    }

    /** Re-create BLE links (after the user grants BLUETOOTH_CONNECT or turns Bluetooth on). */
    suspend fun reconnectBle() {
        store.current().forEach { ble.link(it) }
    }

    // ---- plumbing ----

    private suspend fun pet(id: PetId): PairedPet = store.get(id) ?: throw F1d0Error.UnknownPet(id)

    private suspend fun target(p: PairedPet): HttpTarget {
        val hosts = buildList {
            if (p.id.value.length == 8) discovery.found.value[p.id.value]?.ip?.let(::add)
            p.lastIp?.let(::add)
            ble.existing(p.id)?.info?.value?.ip?.takeIf { it.isNotEmpty() && it != "0.0.0.0" }?.let(::add)
            p.host?.let { add(if (it.endsWith(".local") || it.first().isDigit()) it else "$it.local") }
        }.distinct()
        return HttpTarget(hosts, store.get(p.id, SecretKind.APP_TOKEN))
    }

    /** One HTTP exchange with the board, serialized per board; remembers the IP that worked. */
    private suspend fun <T> call(id: PetId, block: suspend (HttpTarget) -> Pair<HttpReply, T>): Result<T> = try {
        val p = pet(id)
        val s = session(id)
        val (reply, value) = s.mutex.withLock { block(target(p)) }
        if (reply.host.first().isDigit() && reply.host != p.lastIp) store.update(id) { it.copy(lastIp = reply.host) }
        Result.success(value)
    } catch (e: CancellationException) {
        throw e
    } catch (e: F1d0Error) {
        Result.failure(e)
    } catch (e: Exception) {
        Result.failure(F1d0Error.Unreachable(e))
    }

    private suspend fun get(id: PetId, path: String, timeout: Long = 8): Result<String> =
        call(id) { t -> http.get(t, path, timeout).let { it to it.body } }

    private suspend fun post(id: PetId, path: String, form: Map<String, String?>, timeout: Long = 8): Result<String> =
        call(id) { t -> http.post(t, path, form, timeout).let { it to it.body } }

    private fun <T> Result<String>.parse(f: (String) -> T): Result<T> = mapCatching { body ->
        try {
            f(body)
        } catch (e: Exception) {
            throw F1d0Error.Rejected(200, "bad JSON: ${e.message?.take(80)}")
        }
    }

    // ---- live state ----

    override fun state(petId: PetId): Flow<PetState> {
        val s = session(petId)
        return s.state
            .onStart { watch(s, +1) }
            .onCompletion { watch(s, -1) }
            .distinctUntilChanged()
    }

    @Synchronized
    private fun watch(s: Session, delta: Int) {
        s.watchers += delta
        if (s.watchers > 0 && s.poller == null) {
            discovery.start()
            s.poller = scope.launch { poll(s) }
        } else if (s.watchers <= 0 && s.poller != null) {
            s.watchers = 0
            s.poller?.cancel()
            s.poller = null
            discovery.stop()
        }
    }

    private suspend fun poll(s: Session) = coroutineScope {
        val p = store.get(s.id) ?: return@coroutineScope
        val link = ble.link(p)
        if (link != null) {
            launch { link.quick.collect { q -> if (q != null) mergeQuick(s, q, link) } }
        }
        while (true) {
            refresh(s.id)
            // with live BLE notifications the full HTTP status is only needed now and then
            val bleLive = link?.availability?.value == Availability.AVAILABLE
            delay(if (bleLive) 30_000 else 5_000)
        }
    }

    private fun mergeQuick(s: Session, q: BleProtocol.QuickStatus, link: BleLink) {
        val now = clock()
        val base = s.lastFull ?: skeleton(link.info.value, now)
        val merged = base.copy(
            mood = q.mood,
            moodMode = q.moodMode,
            scene = q.scene,
            needs = Needs(q.energy, q.affection, q.play),
            asleep = q.night || q.napping || (base.asleep && q.mood == Mood.SLEEPY),
            napping = q.napping,
            life = base.life.copy(stage = q.stage),
            presence = base.presence.copy(ble = base.presence.ble.copy(near = q.phoneNear || base.presence.ble.near)),
            network = base.network.copy(
                state = when { q.setupAp -> NetState.SETUP_AP; q.wifiConnected -> NetState.CONNECTED; else -> NetState.NO_NETWORK },
                ip = q.ip ?: base.network.ip,
                rssi = q.wifiRssi,
                setupApOn = q.setupAp,
            ),
            receivedAtMillis = now,
            source = TransportKind.BLE,
        )
        s.state.update { it.copy(status = merged, reachability = Reachability.REACHABLE, lastContactMillis = now, lastError = null) }
    }

    /** A status built from BLE `INFO` alone, before the first HTTP status (e.g. away from home). */
    private fun skeleton(info: BleProtocol.Info?, now: Long) = PetStatus(
        mood = Mood.IDLE, moodMode = MoodMode.AUTO, asleep = false, napping = false, scene = null,
        needs = Needs(50, 50, 50),
        life = PetLife(0, LifeStage.ADULT, null, "", Traits(50, 50, 50, 50)),
        memories = MemoryCounters(0, 0, 0, 0, 0, 0),
        presence = Presence(BlePresence(true, 0, 1, false, 0), WifiPhonePresence(false, false, null)),
        network = NetworkStatus(NetState.fromWire(info?.net ?: 0), info?.ip?.ifEmpty { null }, info?.host?.ifEmpty { null }, 0, false, 0, ""),
        weather = null,
        config = PetConfig(
            info?.name ?: "F1d0", Animal.fromId(info?.animal), DisplayLanguage.IT, parseColor(info?.color ?: ""), "", "", "",
            null, 100, 23, 7, true, true, false,
        ),
        boardTime = null, freeHeapBytes = 0, uptimeSeconds = 0, receivedAtMillis = now, source = TransportKind.BLE,
    )

    override suspend fun refresh(petId: PetId): Result<PetStatus> {
        val s = session(petId)
        val r = get(petId, "/api/status").parse { WireParser.status(it, clock()) }
        r.onSuccess { st ->
            val q = ble.existing(petId)?.takeIf { it.isReady }?.quick?.value
            val status = if (q?.scene != null) st.copy(scene = q.scene, moodMode = q.moodMode) else st
            s.lastFull = status
            s.state.update { PetState(petId, status, Reachability.REACHABLE, clock(), null) }
            learn(petId, status)
        }.onFailure { e ->
            val bleOk = ble.existing(petId)?.isReady == true
            s.state.update {
                it.copy(
                    reachability = if (bleOk) Reachability.REACHABLE else Reachability.UNREACHABLE,
                    lastError = e as? F1d0Error,
                )
            }
        }
        return r
    }

    /** Keep the paired-pet card in sync with what the board says (name, colour, address). */
    private suspend fun learn(id: PetId, st: PetStatus) {
        store.update(id) { p ->
            p.copy(
                name = st.config.name,
                animal = st.config.animal,
                color = st.config.color,
                host = st.network.host ?: p.host,
                lastIp = st.network.ip ?: p.lastIp,
            )
        }
    }

    // ---- actions ----

    override suspend fun perform(petId: PetId, action: PetAction): Result<Unit> {
        val viaHttp: (suspend () -> Result<Unit>)? = when (action) {
            PetAction.Find -> null
            PetAction.ShowClock -> { { post(petId, "/api/info", emptyMap()).map { } } }
            else -> { { post(petId, "/api/act", mapOf("action" to action.httpActionId)).map { } } }
        }
        return httpThenBle(petId, viaHttp) { it.perform(action) }.also { if (it.isSuccess) nudge(petId) }
    }

    override suspend fun setMood(petId: PetId, mood: Mood?, duration: MoodDuration): Result<Unit> =
        httpThenBle(petId, {
            post(petId, "/api/mood", mapOf("mood" to (mood?.id ?: "auto"), "ms" to duration.millis.toString())).map { }
        }) { it.setMood(mood, duration) }.also { if (it.isSuccess) nudge(petId) }

    private suspend fun httpThenBle(
        petId: PetId,
        viaHttp: (suspend () -> Result<Unit>)?,
        viaBle: suspend (BleLink) -> Result<Unit>,
    ): Result<Unit> {
        val first = viaHttp?.invoke()
        if (first != null && (first.isSuccess || first.exceptionOrNull() !is F1d0Error.Unreachable)) return first
        val link = ble.existing(petId) ?: store.get(petId)?.let { ble.link(it) }
        return link?.let { viaBle(it) } ?: first ?: Result.failure(F1d0Error.Unsupported("needs Bluetooth"))
    }

    /** Refresh soon after a change so the UI does not wait for the next poll. */
    private fun nudge(id: PetId) {
        if (session(id).watchers > 0) scope.launch { delay(600); refresh(id) }
    }

    // ---- memories ----

    override suspend fun diary(petId: PetId): Result<List<DiaryEntry>> = get(petId, "/api/diary").parse(WireParser::diary)

    // ---- settings ----

    override suspend fun updateConfig(petId: PetId, update: ConfigUpdate): Result<Unit> {
        val form = try {
            configForm(update)
        } catch (e: F1d0Error) {
            return Result.failure(e)
        }
        if (form.isEmpty()) return Result.success(Unit)
        return post(petId, "/api/config", form).map { }.also { if (it.isSuccess) nudge(petId) }
    }

    override suspend fun joinWifi(petId: PetId, ssid: String, password: String?, open: Boolean): Result<WifiJoinResult> {
        if (ssid.isEmpty() || ssid.toByteArray().size > 32) return Result.failure(F1d0Error.InvalidInput("ssid", "1-32 bytes"))
        val form = buildMap {
            put("ssid", ssid)
            if (open) put("nopass", "1") else if (!password.isNullOrEmpty()) put("pass", password)
        }
        return post(petId, "/api/config", form).map { WifiJoinResult(WireParser.ok(it).restart) }
    }

    override suspend fun scanWifi(petId: PetId): Result<List<WifiNetwork>> = get(petId, "/api/scan", 15).parse(WireParser::scan)

    override suspend fun savedNetworks(petId: PetId): Result<SavedNetworks> = get(petId, "/api/networks").parse(WireParser::networks)

    override suspend fun forgetNetwork(petId: PetId, ssid: String): Result<Unit> =
        post(petId, "/api/networks", mapOf("forget" to ssid)).map { }

    // ---- friends ----

    override suspend fun friends(petId: PetId): Result<FriendsInfo> = get(petId, "/api/friends").parse(WireParser::friends)
    override suspend fun addFriend(petId: PetId, friend: FriendId) = post(petId, "/api/friends", mapOf("add" to friend.hex)).map { }
    override suspend fun removeFriend(petId: PetId, friend: FriendId) = post(petId, "/api/friends", mapOf("remove" to friend.hex)).map { }
    override suspend fun setFriendSide(petId: PetId, friend: FriendId, side: FriendSide) =
        post(petId, "/api/friends", mapOf("side" to "${friend.hex}:${side.wire}")).map { }
    override suspend fun throwBall(petId: PetId, friend: FriendId) = post(petId, "/api/friends", mapOf("ball" to friend.hex)).map { }

    // ---- this phone ----

    override suspend fun openBlePairingWindow(petId: PetId) = post(petId, "/api/ble", mapOf("action" to "pair")).map { }
    override suspend fun forgetBlePhones(petId: PetId) = post(petId, "/api/ble", mapOf("action" to "forget")).map { }
    override suspend fun registerThisPhoneOnWifi(petId: PetId) = post(petId, "/api/phone", mapOf("action" to "this")).map { }
    override suspend fun forgetPhoneOnWifi(petId: PetId) = post(petId, "/api/phone", mapOf("action" to "forget")).map { }

    // ---- notifications ----

    override suspend fun notificationCounters(petId: PetId): Result<NotificationCounters> =
        get(petId, "/api/notify").parse(WireParser::notifyDto).map { d ->
            // the page shows this token in clear anyway; keep it for HTTP delivery without app token
            if (d.token != store.get(petId, SecretKind.NOTIFY_TOKEN)) store.put(petId, SecretKind.NOTIFY_TOKEN, d.token.ifEmpty { null })
            WireParser.notifyCounters(d)
        }

    override suspend fun sendNotification(petId: PetId, event: NotifyEvent): Result<Unit> {
        val link = ble.existing(petId) ?: store.get(petId)?.let { ble.link(it) }
        if (link != null) {
            val r = link.notify(event)
            if (r.isSuccess) return r
        }
        val ntf = if (store.get(petId, SecretKind.APP_TOKEN) == null) store.get(petId, SecretKind.NOTIFY_TOKEN) else null
        val form = mapOf(
            "type" to event.type.id,
            "from" to event.from?.let { BleProtocol.transliterate(it).take(63) }?.ifEmpty { null },
            "app" to event.app?.let { BleProtocol.transliterate(it).take(31) }?.ifEmpty { null },
            "token" to ntf,
        )
        return post(petId, "/api/notify", form, timeout = 5).map { }
    }

    override suspend fun renewNotifyToken(petId: PetId): Result<Unit> =
        post(petId, "/api/notify", mapOf("type" to "token_new", "token" to store.get(petId, SecretKind.NOTIFY_TOKEN)))
            .mapCatching { notificationCounters(petId).getOrThrow() }.map { }

    override suspend fun clearNotifyToken(petId: PetId): Result<Unit> =
        post(petId, "/api/notify", mapOf("type" to "token_clear", "token" to store.get(petId, SecretKind.NOTIFY_TOKEN)))
            .map { store.put(petId, SecretKind.NOTIFY_TOKEN, null) }

    // ---- info / update ----

    override suspend fun version(petId: PetId): Result<VersionInfo> = get(petId, "/api/version").parse(WireParser::version)

    override fun otaState(petId: PetId): Flow<OtaState> = flow {
        while (true) {
            get(petId, "/api/ota").parse(WireParser::ota).onSuccess { emit(it) }
            delay(1_000)
        }
    }.distinctUntilChanged()

    override suspend fun uploadFirmware(petId: PetId, image: FirmwareImage, onProgress: (Float) -> Unit): Result<OtaState> =
        call(petId) { t -> http.upload(t, "/api/ota", image.sizeBytes, image.open, onProgress).let { it to it.body } }
            .parse(WireParser::ota)

    override suspend fun installFirmwareFromGitHub(petId: PetId, tag: String): Result<OtaState> {
        if (!Regex("""^v\d+\.\d+\.\d+$""").matches(tag)) return Result.failure(F1d0Error.InvalidInput("tag", tag))
        return post(petId, "/api/ota", mapOf("tag" to tag), timeout = 15).parse(WireParser::ota)
    }

    override suspend fun latestFirmwareRelease(): Result<FirmwareRelease> = runCatching {
        val (r, _) = ReleaseSelector.latestFirmware(github.list()) ?: throw F1d0Error.Rejected(404, "no firmware release")
        FirmwareRelease(r.tag, r.name ?: r.tag, r.publishedAtMillis, r.body)
    }.recoverCatching { throw if (it is F1d0Error) it else F1d0Error.Unreachable(it) }

    // ---- onboarding ----

    override suspend fun probe(address: String): Result<PetProbe> = try {
        val t = HttpTarget(listOf(address.trim().removePrefix("http://").trimEnd('/')), null)
        val st = WireParser.status(http.get(t, "/api/status").body, clock())
        val id = runCatching { WireParser.friends(http.get(t, "/api/friends").body).ownId.hex }.getOrNull()
            ?.takeIf { Regex("^[0-9a-f]{8}$").matches(it) && it != "00000000" }
        val fw = runCatching { WireParser.version(http.get(t, "/api/version").body).version }.getOrNull()
        Result.success(
            PetProbe(
                id = id?.let(::PetId) ?: PetId.ofHost(address), name = st.config.name, animal = st.config.animal,
                color = st.config.color, host = st.network.host, ip = st.network.ip ?: address.takeIf { it.first().isDigit() },
                ageDays = st.life.ageDays, stage = st.life.stage, firmwareVersion = fw,
            ),
        )
    } catch (e: CancellationException) {
        throw e
    } catch (e: F1d0Error) {
        Result.failure(e)
    } catch (e: Exception) {
        Result.failure(F1d0Error.Unreachable(e))
    }

    companion object {
        /** `POST /api/config` fields for [u] (validated like `web.c`). */
        fun configForm(u: ConfigUpdate): Map<String, String> = buildMap {
            u.name?.let { n ->
                val clean = n.filter { it.code in 0x20..0x7E }
                if (clean != n) throw F1d0Error.InvalidInput("name", "ASCII only")
                if (clean.length > 31) throw F1d0Error.InvalidInput("name", "max 31 characters")
                put("name", clean)
            }
            u.animal?.let { put("animal", it.id) }
            u.sex?.let { put("sex", it.id) }
            u.displayLanguage?.let { put("lang", it.id) }
            u.color?.let { put("color", "%06x".format(it and 0xFFFFFF)) }
            u.timezone?.let { put("tz", it) }
            u.place?.let { put("place", it) }
            if (u.clearLocation) {
                put("lat", ""); put("lon", "")
            } else u.location?.let {
                if (it.lat !in -90.0..90.0 || it.lon !in -180.0..180.0) throw F1d0Error.InvalidInput("location", "out of range")
                put("lat", "%.4f".format(java.util.Locale.ROOT, it.lat)); put("lon", "%.4f".format(java.util.Locale.ROOT, it.lon))
            }
            u.brightness?.let { put("bright", it.coerceIn(5, 100).toString()) }
            u.nightFrom?.let { put("night_from", (it.mod(24)).toString()) }
            u.nightTo?.let { put("night_to", (it.mod(24)).toString()) }
            u.infoAuto?.let { put("info_auto", if (it) "1" else "0") }
            u.ledOn?.let { put("led_on", if (it) "1" else "0") }
            u.ledNight?.let { put("led_night", if (it) "1" else "0") }
        }
    }
}
