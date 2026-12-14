package io.github.fpellizz.f1d0.data.discovery

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.os.Build
import android.util.Log
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withTimeoutOrNull
import java.net.Inet4Address
import java.util.concurrent.Executors
import kotlin.coroutines.resume

/** A board found on the LAN through mDNS `_f1d0._tcp` (TXT `id`, `name`, `v`). */
data class DiscoveredPet(
    /** 8 hex, lower case (TXT `id`). */
    val petId: String,
    val name: String?,
    val firmware: String?,
    val ip: String,
    val port: Int,
    val seenAtMillis: Long,
)

/**
 * mDNS discovery of the boards (`net.c` publishes `_f1d0._tcp` with TXT `id=<pet_id>`).
 * Runs while [start]ed (the repository starts it while some pet state is observed): Android NSD
 * costs battery and multicast lock. Results are kept after [stop] as hints.
 */
class PetDiscovery(context: Context, private val scope: CoroutineScope) {

    private val nsd = context.getSystemService(NsdManager::class.java)
    private val _found = MutableStateFlow<Map<String, DiscoveredPet>>(emptyMap())
    val found: StateFlow<Map<String, DiscoveredPet>> = _found.asStateFlow()

    private var listener: NsdManager.DiscoveryListener? = null
    private val toResolve = Channel<NsdServiceInfo>(Channel.UNLIMITED)
    private val executor = Executors.newSingleThreadExecutor()
    private var users = 0

    init {
        // one resolve at a time (NsdManager fails with FAILURE_ALREADY_ACTIVE otherwise, API < 34)
        scope.launch {
            for (info in toResolve) {
                val r = withTimeoutOrNull(5_000) { resolve(info) } ?: continue
                val attrs = r.attributes
                val id = attrs["id"]?.let { String(it) }?.lowercase()?.takeIf { HEX8.matches(it) } ?: continue
                val ip = hostAddress(r) ?: continue
                val pet = DiscoveredPet(
                    id, attrs["name"]?.let { String(it) }, attrs["v"]?.let { String(it) }, ip, r.port,
                    System.currentTimeMillis(),
                )
                _found.update { it + (id to pet) }
            }
        }
    }

    @Synchronized
    fun start() {
        if (users++ > 0 || nsd == null) return
        val l = object : NsdManager.DiscoveryListener {
            override fun onDiscoveryStarted(serviceType: String) = Unit
            override fun onDiscoveryStopped(serviceType: String) = Unit
            override fun onStartDiscoveryFailed(serviceType: String, errorCode: Int) {
                Log.w(TAG, "discovery failed: $errorCode")
            }
            override fun onStopDiscoveryFailed(serviceType: String, errorCode: Int) = Unit
            override fun onServiceFound(info: NsdServiceInfo) {
                toResolve.trySend(info)
            }
            override fun onServiceLost(info: NsdServiceInfo) = Unit // keep the hint: the IP rarely changes
        }
        listener = l
        runCatching { nsd.discoverServices(SERVICE, NsdManager.PROTOCOL_DNS_SD, l) }
            .onFailure { Log.w(TAG, "discoverServices", it) }
    }

    @Synchronized
    fun stop() {
        if (users == 0 || --users > 0) return
        listener?.let { l -> runCatching { nsd?.stopServiceDiscovery(l) } }
        listener = null
    }

    @Suppress("DEPRECATION")
    private suspend fun resolve(info: NsdServiceInfo): NsdServiceInfo? = suspendCancellableCoroutine { cont ->
        val m = nsd ?: return@suspendCancellableCoroutine cont.resume(null)
        if (Build.VERSION.SDK_INT >= 34) {
            val cb = object : NsdManager.ServiceInfoCallback {
                override fun onServiceInfoCallbackRegistrationFailed(errorCode: Int) {
                    if (cont.isActive) cont.resume(null)
                }
                override fun onServiceUpdated(serviceInfo: NsdServiceInfo) {
                    if (cont.isActive && serviceInfo.hostAddresses.isNotEmpty()) {
                        cont.resume(serviceInfo)
                        runCatching { m.unregisterServiceInfoCallback(this) }
                    }
                }
                override fun onServiceLost() = Unit
                override fun onServiceInfoCallbackUnregistered() = Unit
            }
            runCatching { m.registerServiceInfoCallback(info, executor, cb) }.onFailure { if (cont.isActive) cont.resume(null) }
            cont.invokeOnCancellation { runCatching { m.unregisterServiceInfoCallback(cb) } }
        } else {
            m.resolveService(info, object : NsdManager.ResolveListener {
                override fun onResolveFailed(serviceInfo: NsdServiceInfo, errorCode: Int) {
                    if (cont.isActive) cont.resume(null)
                }
                override fun onServiceResolved(serviceInfo: NsdServiceInfo) {
                    if (cont.isActive) cont.resume(serviceInfo)
                }
            })
        }
    }

    @Suppress("DEPRECATION")
    private fun hostAddress(info: NsdServiceInfo): String? {
        val all = if (Build.VERSION.SDK_INT >= 34) info.hostAddresses else listOfNotNull(info.host)
        return (all.firstOrNull { it is Inet4Address } ?: all.firstOrNull())?.hostAddress
    }

    companion object {
        private const val TAG = "F1d0Nsd"
        const val SERVICE = "_f1d0._tcp."
        private val HEX8 = Regex("^[0-9a-f]{8}$")
    }
}
