package io.github.fpellizz.f1d0.ui.dashboard

import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.DiaryEntry
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetAction
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.PetState
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.ui.common.UiText
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch
import javax.inject.Inject

/** A paired pet with its live state, for the switcher sheet. */
data class PetEntry(val pet: PairedPet, val state: PetState?)

@OptIn(ExperimentalCoroutinesApi::class)
@HiltViewModel
class DashboardViewModel @Inject constructor(
    store: PairedPetStore,
    repository: PetRepository,
) : PetViewModel(store, repository) {

    /** All paired pets with their live state (sheet rows: "Gatta · in casa · felice"). */
    val entries: StateFlow<List<PetEntry>> = store.pets.flatMapLatest { pets ->
        if (pets.isEmpty()) flowOf(emptyList())
        else combine(pets.map { p -> repository.state(p.id).map { PetEntry(p, it) } }) { it.toList() }
    }.stateIn(viewModelScope, SharingStarted.WhileSubscribed(5_000), emptyList())

    private val _lastDiary = MutableStateFlow<DiaryEntry?>(null)
    val lastDiary: StateFlow<DiaryEntry?> = _lastDiary.asStateFlow()

    /** Bumped after a successful caress: the screen squishes the portrait. */
    private val _caressed = MutableStateFlow(0)
    val caressed: StateFlow<Int> = _caressed.asStateFlow()

    init {
        // diary: on pet change and whenever the memories counters move (a new line is likely)
        viewModelScope.launch {
            val trigger: Flow<Pair<PetId?, Long>> = petState.map { s ->
                s?.petId to (s?.status?.memories?.let { it.pets + it.plays + it.flies + it.farts + it.arrivals } ?: -1L)
            }.distinctUntilChanged()
            trigger.collect { (id, _) -> if (id != null) loadDiary(id) }
        }
    }

    private suspend fun loadDiary(id: PetId) {
        repository.diary(id).onSuccess { _lastDiary.value = it.firstOrNull() }
    }

    override suspend fun onRefresh(id: PetId) = loadDiary(id)

    fun select(id: PetId) {
        viewModelScope.launch {
            store.select(id)
            _lastDiary.value = null
        }
    }

    fun caress() = op(key = "caress", ok = UiText.of(R.string.dash_caress_toast), onSuccess = { _: Unit -> _caressed.value++ }) {
        repository.perform(it, PetAction.Cuddle)
    }
}
