package io.github.fpellizz.f1d0.ui.memories

import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.DiaryEntry
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.ui.common.errorText
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import javax.inject.Inject

@HiltViewModel
class MemoriesViewModel @Inject constructor(
    store: PairedPetStore,
    repository: PetRepository,
) : PetViewModel(store, repository) {

    /** null = not loaded yet. */
    private val _diary = MutableStateFlow<List<DiaryEntry>?>(null)
    val diary: StateFlow<List<DiaryEntry>?> = _diary.asStateFlow()

    init {
        viewModelScope.launch {
            pet.map { it?.id }.distinctUntilChanged().collect { id ->
                _diary.value = null
                if (id != null) load(id, quiet = false)
            }
        }
        // the web page reloads the diary every 10 s while Memories is open
        viewModelScope.launch {
            while (isActive) {
                delay(10_000)
                petId?.let { load(it, quiet = true) }
            }
        }
    }

    private suspend fun load(id: PetId, quiet: Boolean) {
        repository.diary(id)
            .onSuccess { _diary.value = it }
            .onFailure { if (!quiet) message(errorText(it, petName)) }
    }

    override suspend fun onRefresh(id: PetId) = load(id, quiet = true)
}
