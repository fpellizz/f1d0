package io.github.fpellizz.f1d0.ui.onboarding

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PairingManager
import io.github.fpellizz.f1d0.core.PairingStep
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.PetProbe
import io.github.fpellizz.f1d0.core.pairing.QrPayload
import kotlinx.coroutines.Job
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.receiveAsFlow
import kotlinx.coroutines.launch
import javax.inject.Inject

sealed interface FoundProbe {
    data object Loading : FoundProbe
    data object Failed : FoundProbe

    /** [probe] is null when the QR gave no host to ask (pairing goes on over BLE anyway). */
    data class Ready(val probe: PetProbe?) : FoundProbe
}

@HiltViewModel
class FoundViewModel @Inject constructor(
    private val repository: PetRepository,
    private val store: PairedPetStore,
    private val pairing: PairingManager,
) : ViewModel() {

    private val _probe = MutableStateFlow<FoundProbe>(FoundProbe.Loading)
    val probe: StateFlow<FoundProbe> = _probe.asStateFlow()

    /** Null before the user taps "Associa". */
    private val _step = MutableStateFlow<PairingStep?>(null)
    val step: StateFlow<PairingStep?> = _step.asStateFlow()

    private val _paired = Channel<Unit>(Channel.BUFFERED)
    val paired: Flow<Unit> = _paired.receiveAsFlow()

    private var loadedKey: Pair<String, String?>? = null
    private var payload: QrPayload? = null
    private var address: String = ""
    private var pairingJob: Job? = null
    private var done = false

    fun load(address: String, pairingUri: String?) {
        val key = address to pairingUri
        if (key == loadedKey) return
        loadedKey = key
        val parsed = pairingUri?.let(QrPayload::parse)
        val host = address.ifBlank { (parsed as? QrPayload.AppPairing)?.host?.let(::withLocal).orEmpty() }
        this.address = host
        payload = parsed?.takeUnless { it is QrPayload.SetupWifi } ?: QrPayload.WebPage(host)
        android.util.Log.i("F1d0Found", "load: qr=${parsed?.let { it::class.simpleName }} uriLen=${pairingUri?.length} -> ${payload?.let { it::class.simpleName }}")
        probe()
    }

    fun probe() {
        if (address.isBlank()) {
            _probe.value = FoundProbe.Ready(null)
            return
        }
        _probe.value = FoundProbe.Loading
        viewModelScope.launch {
            repository.probe(address)
                .onSuccess { _probe.value = FoundProbe.Ready(it) }
                .onFailure { _probe.value = FoundProbe.Failed }
        }
    }

    fun pair() {
        val p = payload ?: return
        pairingJob?.cancel()
        _step.value = PairingStep.Connecting
        pairingJob = viewModelScope.launch {
            pairing.pair(p).collect { step ->
                if (step is PairingStep.Done) {
                    done = true
                    store.select(step.petId)
                    _step.value = step
                    _paired.send(Unit)
                } else {
                    _step.value = step
                }
            }
        }
    }

    fun confirmCode(accepted: Boolean) = pairing.confirmCode(accepted)

    override fun onCleared() {
        pairingJob?.cancel()
        if (!done) pairing.cancel()
    }

    /** `luna` → `luna.local`; IPs and names with a dot stay as they are. */
    private fun withLocal(host: String): String =
        if (host.contains('.') || host.contains(':')) host else "$host.local"
}
