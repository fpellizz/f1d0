package io.github.fpellizz.f1d0.ui.user

import android.content.Intent
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.ForwardSettings
import io.github.fpellizz.f1d0.core.NotificationForwarding
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.NotificationCounters
import io.github.fpellizz.f1d0.core.model.NotifyType
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.ui.common.UiText
import io.github.fpellizz.f1d0.ui.common.errorText
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch
import java.time.LocalTime
import javax.inject.Inject

@OptIn(ExperimentalCoroutinesApi::class)
@HiltViewModel
class UserViewModel @Inject constructor(
    store: PairedPetStore,
    repository: PetRepository,
    private val forwarding: NotificationForwarding,
) : PetViewModel(store, repository) {

    val settings: StateFlow<ForwardSettings> = forwarding.settings
        .stateIn(viewModelScope, SharingStarted.WhileSubscribed(5_000), ForwardSettings())

    val pets: StateFlow<List<PairedPet>> = store.pets
        .stateIn(viewModelScope, SharingStarted.WhileSubscribed(5_000), emptyList())

    /** Reachability of every paired pet, for the "I tuoi F1d0" list. */
    val reachability: StateFlow<Map<PetId, Reachability>> = store.pets.flatMapLatest { list ->
        if (list.isEmpty()) flowOf(emptyMap())
        else combine(list.map { p -> repository.state(p.id).map { p.id to it.reachability } }) { it.toMap() }
    }.stateIn(viewModelScope, SharingStarted.WhileSubscribed(5_000), emptyMap())

    private val _counters = MutableStateFlow<NotificationCounters?>(null)
    val counters: StateFlow<NotificationCounters?> = _counters.asStateFlow()

    private val _listenerAccess = MutableStateFlow(forwarding.hasListenerAccess())
    val listenerAccess: StateFlow<Boolean> = _listenerAccess.asStateFlow()

    private val _testBusy = MutableStateFlow<NotifyType?>(null)
    val testBusy: StateFlow<NotifyType?> = _testBusy.asStateFlow()

    init {
        viewModelScope.launch {
            pet.collect { p -> if (p != null) loadCounters(p.id) else _counters.value = null }
        }
    }

    private suspend fun loadCounters(id: PetId) {
        repository.notificationCounters(id).onSuccess { _counters.value = it }
    }

    override suspend fun onRefresh(id: PetId) {
        loadCounters(id)
        recheckAccess()
    }

    /** Called on resume: the user may have granted notification access in system settings. */
    fun recheckAccess() {
        _listenerAccess.value = forwarding.hasListenerAccess()
    }

    fun accessSettingsIntent(): Intent = forwarding.accessSettingsIntent()

    // ---- this phone

    private fun <T> phoneOp(key: String, ok: UiText, block: suspend (PetId) -> Result<T>) =
        op(key = key, ok = ok, onSuccess = { _: T -> petId?.let { id -> viewModelScope.launch { repository.refresh(id) } } }, block = block)

    fun forgetBlePhones() = phoneOp("bt_forget", UiText.of(R.string.user_bt_forgot)) { repository.forgetBlePhones(it) }

    fun registerWifiPhone() =
        phoneOp("wifi_register", UiText.of(R.string.user_wifi_registered, petName ?: "F1d0")) { repository.registerThisPhoneOnWifi(it) }

    fun forgetWifiPhone() = phoneOp("wifi_forget", UiText.of(R.string.user_wifi_forgot)) { repository.forgetPhoneOnWifi(it) }

    // ---- forwarding

    fun update(transform: (ForwardSettings) -> ForwardSettings) {
        viewModelScope.launch { forwarding.update(transform) }
    }

    fun sendTest(type: NotifyType) {
        viewModelScope.launch {
            _testBusy.value = type
            try {
                forwarding.sendTest(type)
                    .onSuccess { message(UiText.of(R.string.user_test_sent)); petId?.let { loadCounters(it) } }
                    .onFailure { message(errorText(it, petName)) }
            } finally {
                _testBusy.value = null
            }
        }
    }

    fun renewToken() = op(key = "token", ok = UiText.of(R.string.user_token_renewed), onSuccess = { _: Unit -> reloadCounters() }) { repository.renewNotifyToken(it) }

    fun clearToken() = op(key = "token", ok = UiText.of(R.string.user_token_cleared), onSuccess = { _: Unit -> reloadCounters() }) { repository.clearNotifyToken(it) }

    private fun reloadCounters() {
        petId?.let { id -> viewModelScope.launch { loadCounters(id) } }
    }

    // ---- pets

    fun setPetNotify(pet: PairedPet, enabled: Boolean) {
        viewModelScope.launch { store.upsert(pet.copy(notifyEnabled = enabled)) }
    }

    /** Remove [id] from this phone; [onNoPetsLeft] is called if it was the last one. */
    fun removePet(id: PetId, onNoPetsLeft: () -> Unit) {
        viewModelScope.launch {
            store.remove(id)
            if (store.pets.first().isEmpty()) onNoPetsLeft()
        }
    }

}
