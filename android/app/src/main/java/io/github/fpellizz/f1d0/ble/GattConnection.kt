package io.github.fpellizz.f1d0.ble

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.content.Context
import android.os.Build
import android.util.Log
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeout
import java.util.UUID

/** GATT failure: [status] is the ATT/GATT status (0x80–0x83 = F1d0 application errors). */
class GattException(val status: Int, message: String = "GATT status 0x%02x".format(status)) : Exception(message) {
    val isAuthError: Boolean get() = status == 0x05 || status == 0x0F || status == 0x08 || status == BleProtocol.ERR_NOT_APP
}

enum class LinkState { DISCONNECTED, CONNECTING, CONNECTED, READY }

/**
 * One GATT client connection with a serial operation queue (Android allows a single outstanding
 * GATT operation per connection). Callers need BLUETOOTH_CONNECT (checked by [BleManager]).
 *
 * [autoConnect] = true keeps the connection persistent: Android reconnects by itself when the
 * board comes back in range (protocollo-ble.md §3.3).
 */
@SuppressLint("MissingPermission")
class GattConnection(
    private val context: Context,
    val device: BluetoothDevice,
    private val autoConnect: Boolean,
) {
    private val _state = MutableStateFlow(LinkState.DISCONNECTED)
    val state: StateFlow<LinkState> = _state.asStateFlow()

    private val _notifications = MutableSharedFlow<Pair<UUID, ByteArray>>(extraBufferCapacity = 16)
    val notifications: SharedFlow<Pair<UUID, ByteArray>> = _notifications

    /** Fired after each (re)connection once services are discovered; collectors re-subscribe. */
    private val _ready = MutableSharedFlow<Unit>(extraBufferCapacity = 4)
    val ready: SharedFlow<Unit> = _ready

    private val ops = Mutex()
    @Volatile private var pending: CompletableDeferred<ByteArray>? = null
    @Volatile private var gatt: BluetoothGatt? = null
    @Volatile private var refreshed = false   /* GATT cache dropped once on this link */
    @Volatile private var closed = false

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            if (newState == BluetoothProfile.STATE_CONNECTED) {
                _state.value = LinkState.CONNECTED
                if (!g.requestMtu(BleProtocol.MTU)) g.discoverServices()
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                _state.value = LinkState.DISCONNECTED
                pending?.completeExceptionally(GattException(status, "disconnected ($status)"))
                if (!autoConnect || closed) {
                    runCatching { g.close() }
                    if (gatt === g) gatt = null
                }
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, mtu: Int, status: Int) {
            g.discoverServices()
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
            // Android caches the GATT table of bonded devices: a board bonded for presence before
            // the app service existed shows the old table. Drop the cache and discover once more.
            if (status == BluetoothGatt.GATT_SUCCESS && g.getService(BleProtocol.SERVICE) == null && !refreshed) {
                refreshed = true
                val ok = runCatching { g.javaClass.getMethod("refresh").invoke(g) as Boolean }.getOrDefault(false)
                Log.i(TAG, "app service missing: GATT cache refresh=$ok, discovering again")
                if (ok) {
                    g.discoverServices()
                    return
                }
            }
            if (status == BluetoothGatt.GATT_SUCCESS) {
                _state.value = LinkState.READY
                _ready.tryEmit(Unit)
            } else {
                Log.w(TAG, "discovery failed $status")
                g.disconnect()
            }
        }

        @Deprecated("API < 33")
        override fun onCharacteristicRead(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
            @Suppress("DEPRECATION")
            done(status, c.value ?: ByteArray(0))
        }

        override fun onCharacteristicRead(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray, status: Int) {
            done(status, value)
        }

        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
            done(status, ByteArray(0))
        }

        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) {
            done(status, ByteArray(0))
        }

        @Deprecated("API < 33")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            @Suppress("DEPRECATION")
            _notifications.tryEmit(c.uuid to (c.value ?: return))
        }

        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) {
            _notifications.tryEmit(c.uuid to value)
        }
    }

    private fun done(status: Int, value: ByteArray) {
        val p = pending ?: return
        if (status == BluetoothGatt.GATT_SUCCESS) p.complete(value) else p.completeExceptionally(GattException(status))
    }

    fun connect() {
        if (closed || gatt != null) return
        refreshed = false
        _state.value = LinkState.CONNECTING
        gatt = device.connectGatt(context, autoConnect, callback, BluetoothDevice.TRANSPORT_LE)
    }

    /** Wait until services are discovered. */
    suspend fun awaitReady(timeoutMs: Long) {
        withTimeout(timeoutMs) { state.first { it == LinkState.READY } }
    }

    suspend fun read(uuid: UUID, timeoutMs: Long = 10_000): ByteArray = op(timeoutMs) { g ->
        g.readCharacteristic(chr(g, uuid))
    }

    suspend fun write(uuid: UUID, value: ByteArray, timeoutMs: Long = 10_000) {
        op(timeoutMs) { g ->
            val c = chr(g, uuid)
            if (Build.VERSION.SDK_INT >= 33) {
                g.writeCharacteristic(c, value, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) == BluetoothStatusCodes.SUCCESS
            } else {
                @Suppress("DEPRECATION")
                c.writeType = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
                @Suppress("DEPRECATION")
                c.value = value
                @Suppress("DEPRECATION")
                g.writeCharacteristic(c)
            }
        }
    }

    suspend fun enableNotifications(uuid: UUID) {
        op(10_000) { g ->
            val c = chr(g, uuid)
            g.setCharacteristicNotification(c, true)
            val d = c.getDescriptor(BleProtocol.CCCD) ?: throw GattException(0x0A, "no CCCD")
            val v = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
            if (Build.VERSION.SDK_INT >= 33) {
                g.writeDescriptor(d, v) == BluetoothStatusCodes.SUCCESS
            } else {
                @Suppress("DEPRECATION")
                d.value = v
                @Suppress("DEPRECATION")
                g.writeDescriptor(d)
            }
        }
    }

    fun hasService(uuid: UUID): Boolean = gatt?.getService(uuid) != null

    private fun chr(g: BluetoothGatt, uuid: UUID): BluetoothGattCharacteristic =
        g.getService(BleProtocol.SERVICE)?.getCharacteristic(uuid) ?: throw GattException(0x0A, "characteristic $uuid missing")

    private suspend fun op(timeoutMs: Long, start: (BluetoothGatt) -> Boolean): ByteArray = ops.withLock {
        val g = gatt?.takeIf { _state.value == LinkState.READY } ?: throw GattException(0x85, "not connected")
        val d = CompletableDeferred<ByteArray>()
        pending = d
        try {
            if (!start(g)) throw GattException(0x85, "operation not started")
            withTimeout(timeoutMs) { d.await() }
        } finally {
            pending = null
        }
    }

    /** Drop the current connection but keep the object usable: [connect] can be called again. */
    fun disconnectForRetry() {
        gatt?.let { g ->
            runCatching { g.disconnect() }
            runCatching { g.close() }
        }
        gatt = null
        _state.value = LinkState.DISCONNECTED
    }

    fun close() {
        closed = true
        gatt?.let { g ->
            runCatching { g.disconnect() }
            runCatching { g.close() }
        }
        gatt = null
        _state.value = LinkState.DISCONNECTED
        pending?.completeExceptionally(GattException(0x85, "closed"))
    }

    companion object {
        private const val TAG = "F1d0Gatt"
    }
}
