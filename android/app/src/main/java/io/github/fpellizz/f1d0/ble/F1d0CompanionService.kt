package io.github.fpellizz.f1d0.ble

import android.companion.AssociationInfo
import android.companion.CompanionDeviceService
import dagger.hilt.android.AndroidEntryPoint
import io.github.fpellizz.f1d0.BuildConfig
import io.github.fpellizz.f1d0.data.RealPetRepository
import io.github.fpellizz.f1d0.di.AppScope
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.launch
import javax.inject.Inject
import javax.inject.Provider

/**
 * Bound by the system when an associated board comes into range (startObservingDevicePresence):
 * the process starts and the persistent GATT links are (re)created.
 */
@AndroidEntryPoint
class F1d0CompanionService : CompanionDeviceService() {

    @Inject lateinit var repository: Provider<RealPetRepository>
    @Inject @AppScope lateinit var scope: CoroutineScope

    @Suppress("OVERRIDE_DEPRECATION")
    override fun onDeviceAppeared(associationInfo: AssociationInfo) = reconnect()

    @Deprecated("API < 33")
    override fun onDeviceAppeared(address: String) = reconnect()

    private fun reconnect() {
        if (BuildConfig.USE_FAKE_REPOSITORY) return
        scope.launch { repository.get().reconnectBle() }
    }
}
