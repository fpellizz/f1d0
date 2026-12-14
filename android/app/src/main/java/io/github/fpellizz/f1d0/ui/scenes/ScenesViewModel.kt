package io.github.fpellizz.f1d0.ui.scenes

import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.PetAction
import io.github.fpellizz.f1d0.core.model.Scene
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.ui.common.UiText
import io.github.fpellizz.f1d0.ui.common.labelRes
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import javax.inject.Inject

@HiltViewModel
class ScenesViewModel @Inject constructor(
    store: PairedPetStore,
    repository: PetRepository,
) : PetViewModel(store, repository) {

    /** Scene highlighted as "in onda" for 4 s after it started (mockup `.scene.playing`). */
    private val _playing = MutableStateFlow<Scene?>(null)
    val playing: StateFlow<Scene?> = _playing.asStateFlow()
    private var clear: Job? = null

    fun play(scene: Scene) = op(
        key = scene.actionId,
        ok = UiText.of(R.string.scenes_playing, UiText.of(scene.labelRes())),
        onSuccess = { _: Unit -> mark(scene) },
    ) { repository.perform(it, PetAction.PlayScene(scene)) }

    fun surprise() = op(key = "random", ok = UiText.of(R.string.toast_surprise)) { repository.perform(it, PetAction.Surprise) }

    /** "Prima rimetti l'umore su Auto" → Auto. */
    fun auto() = op(key = "auto", ok = UiText.of(R.string.moods_toast_auto)) { repository.setMood(it, null) }

    private fun mark(scene: Scene) {
        _playing.value = scene
        clear?.cancel()
        clear = viewModelScope.launch {
            delay(4_000)
            _playing.value = null
        }
    }
}
