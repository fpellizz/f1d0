package io.github.fpellizz.f1d0.ble

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Build
import android.util.Log
import io.github.fpellizz.f1d0.core.PairingFailure
import io.github.fpellizz.f1d0.core.PairingManager
import io.github.fpellizz.f1d0.core.PairingStep
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.pairing.QrPayload
import io.github.fpellizz.f1d0.data.RealPetRepository
import io.github.fpellizz.f1d0.data.http.parseColor
import io.github.fpellizz.f1d0.data.store.DataStorePetStore
import io.github.fpellizz.f1d0.data.store.SecretKind
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.FlowCollector
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.selects.select
import kotlinx.coroutines.withTimeoutOrNull

/**
 * QR → BLE pairing (protocollo-ble.md §4.4):
 * companion association → GATT connect → LESC Numeric Comparison bond (code on the board and in
 * the Android dialog, button on the board) → `AUTH` nonce → HMAC proof of the QR secret →
 * app token → `INFO` → paired pet saved.
 */
@SuppressLint("MissingPermission")
class BlePairingManager(
    private val context: Context,
    private val ble: BleManager,
    private val companion: CompanionHelper,
    private val store: DataStorePetStore,
    private val repository: RealPetRepository,
) : PairingManager {

    /** Answers of the user in the app UI (ConfirmCode step). */
    @Volatile private var userEvents = Channel<BondEvent>(Channel.CONFLATED)
    @Volatile private var cancelled = false

    override fun confirmCode(accepted: Boolean) {
        userEvents.trySend(if (accepted) BondEvent.UserAccepted else BondEvent.UserRejected)
    }

    override fun cancel() {
        cancelled = true
        userEvents.trySend(BondEvent.UserRejected)
    }

    private class Abort(val reason: PairingFailure, detail: String? = null) : Exception(detail)

    override fun pair(payload: QrPayload): Flow<PairingStep> = flow {
        cancelled = false
        userEvents = Channel(Channel.CONFLATED)
        Log.i(TAG, "pair: ${payload::class.simpleName}")
        try {
            when (payload) {
                is QrPayload.AppPairing -> pairBle(payload)
                is QrPayload.WebPage -> pairHttp(payload.host)
                is QrPayload.SetupWifi -> emit(PairingStep.Failed(PairingFailure.INVALID_QR, "setup Wi-Fi QR"))
            }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Abort) {
            emit(PairingStep.Failed(if (cancelled) PairingFailure.CANCELLED else e.reason, e.message))
        } catch (e: Exception) {
            Log.w(TAG, "pairing failed", e)
            emit(PairingStep.Failed(if (cancelled) PairingFailure.CANCELLED else PairingFailure.UNKNOWN, e.message))
        }
    }

    private suspend fun FlowCollector<PairingStep>.pairHttp(host: String) {
        emit(PairingStep.Connecting)
        val probe = repository.probe(host).getOrElse { throw Abort(PairingFailure.NOT_FOUND, it.message) }
        val existing = store.get(probe.id)
        store.upsert(
            (existing ?: PairedPet(probe.id, probe.name, probe.animal, probe.color, probe.host, probe.ip, addedAtMillis = System.currentTimeMillis()))
                .copy(name = probe.name, animal = probe.animal, color = probe.color, host = probe.host ?: existing?.host, lastIp = probe.ip ?: existing?.lastIp),
        )
        store.select(probe.id)
        emit(PairingStep.Done(probe.id))
    }

    private suspend fun FlowCollector<PairingStep>.pairBle(qr: QrPayload.AppPairing) {
        if (!ble.hasPermission()) throw Abort(PairingFailure.PERMISSION_DENIED)
        val adapter = ble.adapter ?: throw Abort(PairingFailure.BLUETOOTH_OFF)
        if (!adapter.isEnabled) throw Abort(PairingFailure.BLUETOOTH_OFF)
        val mac = BleProtocol.macWithColons(qr.bleAddress)
        val petId = PetId(qr.petId)

        // 1. companion association (optional: pairing works without it, only background presence is lost)
        var associationId: Int? = companion.associationFor(mac)
        if (associationId == null) {
            withTimeoutOrNull(90_000) {
                companion.associate(mac, "F1d0").collect { ev ->
                    when (ev) {
                        is CompanionHelper.Event.NeedsApproval -> emit(PairingStep.ApproveCompanion(ev.sender))
                        is CompanionHelper.Event.Associated -> associationId = ev.associationId
                        is CompanionHelper.Event.Failed -> Log.i(TAG, "companion association skipped: ${ev.reason}")
                    }
                }
            }
        }
        checkCancelled()

        // 2. connect (direct, the QR gave the identity address: no scan)
        emit(PairingStep.Connecting)
        ble.drop(petId) // a persistent link of a previous pairing would hold the only connection
        val device = adapter.getRemoteDevice(mac)
        val conn = GattConnection(context, device, autoConnect = false)
        val bondEvents = BondWatcher(context, device)
        try {
            // 3. bond with Numeric Comparison. With a stale bond on the board (app reinstalled,
            // bond forgotten on the phone) the first attempt fails with an auth failure
            // (disconnect 0x205) and the board drops the old bond: retry once.
            var attempt = 0
            while (true) {
                conn.connect()
                runCatching { conn.awaitReady(20_000) }.onFailure { throw Abort(PairingFailure.NOT_FOUND, "connection") }
                if (!conn.hasService(BleProtocol.SERVICE)) throw Abort(PairingFailure.NOT_FOUND, "board firmware has no app service")
                if (device.bondState == BluetoothDevice.BOND_BONDED) break
                try {
                    if (!device.createBond()) throw Abort(PairingFailure.BOND_FAILED, "createBond")
                    bond(bondEvents)
                    break
                } catch (e: Abort) {
                    if (e.reason != PairingFailure.BOND_FAILED || attempt++ > 0 || cancelled) throw e
                    Log.i(TAG, "bond failed, retrying once")
                    conn.disconnectForRetry()
                    kotlinx.coroutines.delay(1_500)
                }
            }
            checkCancelled()

            // 4. proof of the QR secret → token
            emit(PairingStep.Authorizing)
            val token = authorize(conn, qr)

            // 5. INFO and save
            val info = runCatching { BleProtocol.parseInfo(conn.read(BleProtocol.CHR_INFO)) }.getOrNull()
            if (info != null && info.id.isNotEmpty() && !info.id.equals(qr.petId, true)) {
                throw Abort(PairingFailure.UNKNOWN, "pet id mismatch")
            }
            val existing = store.get(petId)
            val pet = (existing ?: PairedPet(petId, "F1d0", Animal.DEFAULT, 0xB15CFF, qr.host, null, addedAtMillis = System.currentTimeMillis()))
                .copy(
                    name = info?.name?.ifEmpty { null } ?: existing?.name ?: "F1d0",
                    animal = info?.let { Animal.fromId(it.animal) } ?: existing?.animal ?: Animal.DEFAULT,
                    color = info?.let { parseColor(it.color) } ?: existing?.color ?: 0xB15CFF,
                    host = info?.host?.ifEmpty { null } ?: qr.host ?: existing?.host,
                    lastIp = info?.ip?.takeIf { it.isNotEmpty() && it != "0.0.0.0" } ?: existing?.lastIp,
                    bleAddress = qr.bleAddress,
                    companionAssociationId = associationId ?: existing?.companionAssociationId,
                )
            store.upsert(pet)
            store.put(petId, SecretKind.APP_TOKEN, token)
            store.select(petId)
            if (associationId != null) companion.observePresence(mac)
        } finally {
            bondEvents.close()
            conn.close()
        }
        repository.reconnectBle() // the persistent link takes over
        emit(PairingStep.Done(petId))
    }

    private suspend fun FlowCollector<PairingStep>.bond(events: BondWatcher) {
        withTimeoutOrNull(90_000) {
            var waitingButtonShown = false
            while (true) {
                val ev = select {
                    events.events.onReceive { it }
                    userEvents.onReceive { it }
                }
                when (ev) {
                    is BondEvent.Code -> emit(PairingStep.ConfirmCode("%06d".format(ev.code)))
                    BondEvent.UserAccepted -> if (!waitingButtonShown) {
                        waitingButtonShown = true
                        emit(PairingStep.WaitingBoardButton)
                    }
                    BondEvent.UserRejected -> throw Abort(PairingFailure.CANCELLED)
                    BondEvent.Bonding -> Unit
                    BondEvent.Bonded -> return@withTimeoutOrNull
                    BondEvent.Failed -> throw Abort(PairingFailure.BOND_FAILED)
                }
            }
        } ?: throw Abort(PairingFailure.TIMEOUT, "bond")
    }

    private suspend fun authorize(conn: GattConnection, qr: QrPayload.AppPairing): String {
        // the board needs a moment after ENC_CHANGE; the first read may race the bond
        repeat(3) { attempt ->
            val state = try {
                BleProtocol.parseAuth(conn.read(BleProtocol.CHR_AUTH))
            } catch (e: GattException) {
                if (e.isAuthError && attempt < 2) { kotlinx.coroutines.delay(1_000); return@repeat }
                throw Abort(PairingFailure.BOND_FAILED, e.message)
            }
            when (state) {
                is BleProtocol.AuthState.Token -> return state.hex
                is BleProtocol.AuthState.Nonce -> {
                    val proof = BleProtocol.proof(qr.secret, state.nonce, qr.petId)
                    try {
                        conn.write(BleProtocol.CHR_AUTH, BleProtocol.authWrite(proof, Build.MODEL))
                    } catch (e: GattException) {
                        throw Abort(if (e.status == BleProtocol.ERR_NOT_APP) PairingFailure.SECRET_REJECTED else PairingFailure.UNKNOWN, e.message)
                    }
                    val after = BleProtocol.parseAuth(conn.read(BleProtocol.CHR_AUTH))
                    if (after is BleProtocol.AuthState.Token) return after.hex
                    throw Abort(PairingFailure.SECRET_REJECTED, "no token after proof")
                }
                BleProtocol.AuthState.NeedsQr, null -> throw Abort(PairingFailure.SECRET_REJECTED, "QR window closed")
            }
        }
        throw Abort(PairingFailure.BOND_FAILED, "AUTH not readable")
    }

    private fun checkCancelled() {
        if (cancelled) throw Abort(PairingFailure.CANCELLED)
    }

    companion object {
        private const val TAG = "F1d0Pairing"
    }
}

internal sealed interface BondEvent {
    data class Code(val code: Int) : BondEvent
    data object UserAccepted : BondEvent
    data object UserRejected : BondEvent
    data object Bonding : BondEvent
    data object Bonded : BondEvent
    data object Failed : BondEvent
}

/** Bond state and pairing-code broadcasts of one device. */
@SuppressLint("MissingPermission")
internal class BondWatcher(private val context: Context, private val device: BluetoothDevice) {
    val events = Channel<BondEvent>(Channel.UNLIMITED)

    private val receiver = object : BroadcastReceiver() {
        override fun onReceive(c: Context, i: Intent) {
            val d = if (Build.VERSION.SDK_INT >= 33) i.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE, BluetoothDevice::class.java)
            else @Suppress("DEPRECATION") i.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE)
            if (d?.address != device.address) return
            when (i.action) {
                BluetoothDevice.ACTION_PAIRING_REQUEST -> {
                    val key = i.getIntExtra(BluetoothDevice.EXTRA_PAIRING_KEY, -1)
                    if (key >= 0) events.trySend(BondEvent.Code(key))
                }
                BluetoothDevice.ACTION_BOND_STATE_CHANGED -> when (i.getIntExtra(BluetoothDevice.EXTRA_BOND_STATE, -1)) {
                    BluetoothDevice.BOND_BONDING -> events.trySend(BondEvent.Bonding)
                    BluetoothDevice.BOND_BONDED -> events.trySend(BondEvent.Bonded)
                    BluetoothDevice.BOND_NONE -> events.trySend(BondEvent.Failed)
                }
            }
        }
    }

    init {
        val f = IntentFilter().apply {
            addAction(BluetoothDevice.ACTION_PAIRING_REQUEST)
            addAction(BluetoothDevice.ACTION_BOND_STATE_CHANGED)
            priority = IntentFilter.SYSTEM_HIGH_PRIORITY - 1
        }
        context.registerReceiver(receiver, f, Context.RECEIVER_EXPORTED)
    }

    fun close() {
        runCatching { context.unregisterReceiver(receiver) }
        events.close()
    }
}
