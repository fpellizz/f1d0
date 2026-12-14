package io.github.fpellizz.f1d0.ui

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.PetState
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch
import javax.inject.Inject

/** App-wide state: paired pets, the selected one and its live state (drives the theme colour). */
data class AppUiState(
    val loading: Boolean = true,
    val pets: List<PairedPet> = emptyList(),
    val selected: PairedPet? = null,
    val selectedState: PetState? = null,
) {
    /** Accent colour: live `cfg.color` if known, else the stored one. */
    val petColor: Int get() = selectedState?.status?.config?.color ?: selected?.color ?: 0xB15CFF
}

@OptIn(ExperimentalCoroutinesApi::class)
@HiltViewModel
class AppViewModel @Inject constructor(
    private val store: PairedPetStore,
    repository: PetRepository,
) : ViewModel() {

    private val selectedPet = combine(store.pets, store.selectedPetId) { pets, id ->
        pets to pets.firstOrNull { it.id == id }
    }

    val ui: StateFlow<AppUiState> = selectedPet.flatMapLatest { (pets, sel) ->
        val live = sel?.let { repository.state(it.id) } ?: flowOf(null)
        live.map { AppUiState(loading = false, pets = pets, selected = sel, selectedState = it) }
    }.stateIn(viewModelScope, SharingStarted.WhileSubscribed(5_000), AppUiState())

    fun select(id: PetId) = viewModelScope.launch { store.select(id) }
}
