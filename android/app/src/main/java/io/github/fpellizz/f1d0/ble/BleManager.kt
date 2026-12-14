package io.github.fpellizz.f1d0.ble

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothManager
import android.content.Context
import android.content.pm.PackageManager
import android.util.Log
import io.github.fpellizz.f1d0.core.Availability
import io.github.fpellizz.f1d0.core.Capability
import io.github.fpellizz.f1d0.core.PetTransport
import io.github.fpellizz.f1d0.core.model.F1d0Error
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.MoodDuration
import io.github.fpellizz.f1d0.core.model.NotifyEvent
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetAction
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.PetStatus
import io.github.fpellizz.f1d0.core.model.TransportKind
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.filter
import kotlinx.coroutines.flow.launchIn
import kotlinx.coroutines.flow.onEach
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull
import java.util.concurrent.atomic.AtomicInteger

/** Map a GATT failure to the domain error. */
internal fun Throwable.toF1d0(): F1d0Error = when (this) {
    is F1d0Error -> this
    is GattException -> when (status) {
        BleProtocol.ERR_BUSY -> F1d0Error.Busy("board busy")
        BleProtocol.ERR_UNSUPPORTED -> F1d0Error.Unsupported("ble op")
        BleProtocol.ERR_PARAMS -> F1d0Error.InvalidInput("ble", "invalid parameters")
        else -> if (isAuthError) F1d0Error.NotAuthorized("ble 0x%02x".format(status)) else F1d0Error.Unreachable(this)
    }
    else -> F1d0Error.Unreachable(this)
}

/**
 * Persistent GATT link to one paired board ([PetTransport] for the BLE side). After each
 * (re)connection: read `AUTH` (token, still an app?), read `INFO`, subscribe to `STATUS`.
 */
@SuppressLint("MissingPermission")
class BleLink internal constructor(
    val petId: PetId,
    private val conn: GattConnection,
    parent: CoroutineScope,
    private val onToken: suspend (String) -> Unit,
    private val onInfo: suspend (BleProtocol.Info) -> Unit,
) : PetTransport {

    private val scope = CoroutineScope(parent.coroutineContext + SupervisorJob(parent.coroutineContext[Job]))

    private val _info = MutableStateFlow<BleProtocol.Info?>(null)
    val info: StateFlow<BleProtocol.Info?> = _info.asStateFlow()

    private val _quick = MutableStateFlow<BleProtocol.QuickStatus?>(null)
    val quick: StateFlow<BleProtocol.QuickStatus?> = _quick.asStateFlow()

    /** The board says this phone is not (any more) an app: pair again with the QR. */
    private val _unauthorized = MutableStateFlow(false)
    val unauthorized: StateFlow<Boolean> = _unauthorized.asStateFlow()

    private val _availability = MutableStateFlow(Availability.UNKNOWN)
    override val availability: StateFlow<Availability> = _availability.asStateFlow()

    private val _caps = MutableStateFlow<Set<Capability>>(emptySet())
    override val capabilities: StateFlow<Set<Capability>> = _caps.asStateFlow()

    override val kind = TransportKind.BLE

    private val seq = AtomicInteger((System.currentTimeMillis() and 0xFFFF).toInt())

    init {
        conn.ready.onEach { setup() }.launchIn(scope)
        conn.notifications
            .filter { it.first == BleProtocol.CHR_STATUS }
            .onEach { (_, v) -> BleProtocol.parseStatus(v)?.let { _quick.value = it } }
            .launchIn(scope)
        scope.launch {
            conn.state.collect { s ->
                if (s == LinkState.DISCONNECTED) {
                    _availability.value = Availability.UNREACHABLE
                    _caps.value = emptySet()
                }
            }
        }
        conn.connect()
    }

    val isReady: Boolean get() = conn.state.value == LinkState.READY && _availability.value == Availability.AVAILABLE

    private suspend fun setup() {
        try {
            if (!conn.hasService(BleProtocol.SERVICE)) {
                // old firmware: presence bond only, no app service
                _availability.value = Availability.UNREACHABLE
                return
            }
            when (val a = BleProtocol.parseAuth(conn.read(BleProtocol.CHR_AUTH))) {
                is BleProtocol.AuthState.Token -> {
                    _unauthorized.value = false
                    onToken(a.hex)
                }
                else -> {
                    _unauthorized.value = true
                    _availability.value = Availability.UNREACHABLE
                    return
                }
            }
            BleProtocol.parseInfo(conn.read(BleProtocol.CHR_INFO))?.let {
                _info.value = it
                onInfo(it)
            }
            conn.enableNotifications(BleProtocol.CHR_STATUS)
            BleProtocol.parseStatus(conn.read(BleProtocol.CHR_STATUS))?.let { _quick.value = it }
            _caps.value = setOf(Capability.QUICK_STATUS, Capability.ACT, Capability.MOOD, Capability.NOTIFY, Capability.FIND)
            _availability.value = Availability.AVAILABLE
        } catch (e: Exception) {
            Log.w(TAG, "setup of $petId failed: ${e.message}")
            if (e is GattException && e.isAuthError) _unauthorized.value = true
            _availability.value = Availability.UNREACHABLE
        }
    }

    private suspend fun write(uuid: java.util.UUID, bytes: ByteArray): Result<Unit> {
        if (_unauthorized.value) return Result.failure(F1d0Error.NotAuthorized("pair again"))
        if (!isReady) {
            // a persistent link may be reconnecting: give it a moment
            withTimeoutOrNull(3_000) { _availability.first { it == Availability.AVAILABLE } }
        }
        if (!isReady) return Result.failure(F1d0Error.Unreachable())
        return runCatching { conn.write(uuid, bytes) }.recoverCatching { throw it.toF1d0() }
    }

    override suspend fun status(): Result<PetStatus> = Result.failure(F1d0Error.Unsupported("full status over BLE"))

    override suspend fun perform(action: PetAction): Result<Unit> {
        val b = BleProtocol.cmdAction(action) ?: return Result.failure(F1d0Error.Unsupported("action"))
        return write(BleProtocol.CHR_CMD, b)
    }

    override suspend fun setMood(mood: Mood?, duration: MoodDuration): Result<Unit> =
        write(BleProtocol.CHR_CMD, BleProtocol.cmdMood(mood, duration))

    override suspend fun notify(event: NotifyEvent): Result<Unit> {
        // new seq per write; the board keeps the last 8 per connection to drop replays
        val s = seq.incrementAndGet() and 0xFFFF
        val bytes = BleProtocol.notify(event, s)
        return write(BleProtocol.CHR_NOTIFY, bytes)
    }

    override suspend fun close() {
        conn.close()
        scope.cancel()
    }

    companion object {
        private const val TAG = "F1d0Ble"
    }
}

/**
 * Owns the GATT links of the paired boards (one persistent `autoConnect` link per board, at
 * most [MAX_LINKS]). Needs BLUETOOTH_CONNECT; without it every call returns null / Unreachable.
 */
@SuppressLint("MissingPermission")
class BleManager(
    private val context: Context,
    private val scope: CoroutineScope,
) {
    private val links = mutableMapOf<PetId, BleLink>()

    /** Set by the repository: store tokens / network hints learned over BLE. */
    var onToken: suspend (PetId, String) -> Unit = { _, _ -> }
    var onInfo: suspend (PetId, BleProtocol.Info) -> Unit = { _, _ -> }

    val adapter: BluetoothAdapter? get() = context.getSystemService(BluetoothManager::class.java)?.adapter

    fun hasPermission(): Boolean =
        context.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) == PackageManager.PERMISSION_GRANTED

    fun isUsable(): Boolean = hasPermission() && adapter?.isEnabled == true

    /** Existing link, or a new one when the pet has a BLE address and there is room. */
    @Synchronized
    fun link(pet: PairedPet): BleLink? {
        links[pet.id]?.let { return it }
        val addr = pet.bleAddress ?: return null
        if (!isUsable() || links.size >= MAX_LINKS) return null
        val device = runCatching { adapter!!.getRemoteDevice(BleProtocol.macWithColons(addr)) }.getOrNull() ?: return null
        val conn = GattConnection(context, device, autoConnect = true)
        val l = BleLink(pet.id, conn, scope, { onToken(pet.id, it) }, { onInfo(pet.id, it) })
        links[pet.id] = l
        return l
    }

    @Synchronized
    fun existing(id: PetId): BleLink? = links[id]

    /** Close the links of pets that are no longer paired. */
    suspend fun retain(ids: Set<PetId>) {
        val gone = synchronized(this) { links.keys - ids }
        gone.forEach { drop(it) }
    }

    suspend fun drop(id: PetId) {
        val l = synchronized(this) { links.remove(id) } ?: return
        l.close()
    }

    companion object {
        const val MAX_LINKS = 2
    }
}
