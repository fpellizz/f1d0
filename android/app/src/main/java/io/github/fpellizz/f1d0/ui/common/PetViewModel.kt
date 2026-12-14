package io.github.fpellizz.f1d0.ui.common

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.PetState
import io.github.fpellizz.f1d0.core.model.PetStatus
import io.github.fpellizz.f1d0.core.model.Reachability
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.flow.receiveAsFlow
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

/**
 * Base of the ViewModels that work on the SELECTED pet: exposes it, its live state, one-shot
 * messages for the toast host, a refreshing flag (pull-to-refresh) and [op] to run a repository
 * call with friendly error messages (ux.md §4).
 */
@OptIn(ExperimentalCoroutinesApi::class)
abstract class PetViewModel(
    protected val store: PairedPetStore,
    protected val repository: PetRepository,
) : ViewModel() {

    val pet: StateFlow<PairedPet?> = combine(store.pets, store.selectedPetId) { pets, id -> pets.firstOrNull { it.id == id } }
        .stateIn(viewModelScope, SharingStarted.Eagerly, null)

    val petState: StateFlow<PetState?> = pet.flatMapLatest { p -> p?.let { repository.state(it.id) } ?: flowOf(null) }
        .stateIn(viewModelScope, SharingStarted.WhileSubscribed(5_000), null)

    private val _messages = Channel<UiText>(Channel.BUFFERED)
    val messages: Flow<UiText> = _messages.receiveAsFlow()

    private val _refreshing = MutableStateFlow(false)
    val refreshing: StateFlow<Boolean> = _refreshing.asStateFlow()

    /** Keys of the operations in flight (to show a spinner on the right button). */
    private val _busy = MutableStateFlow<Set<String>>(emptySet())
    val busy: StateFlow<Set<String>> = _busy.asStateFlow()

    protected val petId: PetId? get() = pet.value?.id
    protected val status: PetStatus? get() = petState.value?.status
    protected val petName: String? get() = status?.config?.name ?: pet.value?.name

    val isReachable: Boolean get() = petState.value?.reachability != Reachability.UNREACHABLE

    fun message(text: UiText) {
        _messages.trySend(text)
    }

    /**
     * Run [block] on the selected pet; on success post [ok] (if any) and call [onSuccess],
     * on failure post the mapped error. [key] marks the operation busy meanwhile.
     */
    protected fun <T> op(
        key: String? = null,
        ok: UiText? = null,
        onFailure: ((Throwable) -> Unit)? = null,
        onSuccess: (T) -> Unit = {},
        block: suspend (PetId) -> Result<T>,
    ) {
        val id = petId ?: return
        viewModelScope.launch {
            if (key != null) _busy.update { it + key }
            try {
                block(id)
                    .onSuccess { v -> ok?.let(::message); onSuccess(v) }
                    .onFailure { e -> if (onFailure != null) onFailure(e) else message(errorText(e, petName)) }
            } finally {
                if (key != null) _busy.update { it - key }
            }
        }
    }

    open fun refresh() {
        val id = petId ?: return
        viewModelScope.launch {
            _refreshing.value = true
            try {
                onRefresh(id)
                repository.refresh(id).onFailure { message(errorText(it, petName)) }
            } finally {
                _refreshing.value = false
            }
        }
    }

    /** Extra loads done on pull-to-refresh (diary, friends…). */
    protected open suspend fun onRefresh(id: PetId) {}
}
