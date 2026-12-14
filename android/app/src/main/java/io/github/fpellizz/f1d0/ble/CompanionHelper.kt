package io.github.fpellizz.f1d0.ble

import android.annotation.SuppressLint
import android.bluetooth.le.ScanFilter
import android.companion.AssociationInfo
import android.companion.AssociationRequest
import android.companion.BluetoothLeDeviceFilter
import android.companion.CompanionDeviceManager
import android.content.Context
import android.content.IntentSender
import android.os.Build
import android.util.Log
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import java.util.concurrent.Executor

/**
 * CompanionDeviceManager association of a board (architettura-android.md §4.4): no location
 * permission, background presence, FGS exemptions.
 */
class CompanionHelper(private val context: Context) {

    sealed interface Event {
        data class NeedsApproval(val sender: IntentSender) : Event
        data class Associated(val associationId: Int) : Event
        data class Failed(val reason: String?) : Event
    }

    private val cdm: CompanionDeviceManager? get() = context.getSystemService(CompanionDeviceManager::class.java)

    /** Existing association id for [mac] (colon format), if any. */
    @Suppress("DEPRECATION")
    fun associationFor(mac: String): Int? {
        val m = cdm ?: return null
        return if (Build.VERSION.SDK_INT >= 33) {
            m.myAssociations.firstOrNull { it.deviceMacAddress?.toString().equals(mac, true) }?.id
        } else {
            if (m.associations.any { it.equals(mac, true) }) 0 else null
        }
    }

    @Suppress("DEPRECATION")
    fun associate(mac: String, displayName: String): Flow<Event> = callbackFlow {
        val m = cdm ?: run { trySend(Event.Failed("no CompanionDeviceManager")); close(); return@callbackFlow }
        val filter = BluetoothLeDeviceFilter.Builder()
            .setScanFilter(ScanFilter.Builder().setDeviceAddress(mac).build())
            .build()
        val req = AssociationRequest.Builder()
            .addDeviceFilter(filter)
            .setSingleDevice(true)
            .apply { if (Build.VERSION.SDK_INT >= 33) setDisplayName(displayName) }
            .build()
        val cb = object : CompanionDeviceManager.Callback() {
            override fun onAssociationPending(intentSender: IntentSender) {
                trySend(Event.NeedsApproval(intentSender))
            }

            @Deprecated("API < 33")
            override fun onDeviceFound(intentSender: IntentSender) {
                trySend(Event.NeedsApproval(intentSender))
            }

            override fun onAssociationCreated(associationInfo: AssociationInfo) {
                // only called on API 33+ (the callback does not exist before)
                trySend(Event.Associated(if (Build.VERSION.SDK_INT >= 33) associationInfo.id else 0))
                close()
            }

            override fun onFailure(error: CharSequence?) {
                trySend(Event.Failed(error?.toString()))
                close()
            }
        }
        try {
            if (Build.VERSION.SDK_INT >= 33) m.associate(req, Executor { it.run() }, cb) else m.associate(req, cb, null)
        } catch (e: Exception) {
            Log.w(TAG, "associate", e)
            trySend(Event.Failed(e.message))
            close()
        }
        awaitClose { }
    }

    /** Ask the system to wake the app when the board appears / disappears (needs the association). */
    @SuppressLint("MissingPermission")
    @Suppress("DEPRECATION")
    fun observePresence(mac: String) {
        runCatching { cdm?.startObservingDevicePresence(mac) }.onFailure { Log.w(TAG, "observe presence: ${it.message}") }
    }

    @Suppress("DEPRECATION")
    fun disassociate(associationId: Int?, mac: String?) {
        val m = cdm ?: return
        runCatching {
            if (mac != null) m.stopObservingDevicePresence(mac)
            if (Build.VERSION.SDK_INT >= 33 && associationId != null) m.disassociate(associationId)
            else if (mac != null) m.disassociate(mac)
        }
    }

    companion object {
        private const val TAG = "F1d0Cdm"
    }
}
