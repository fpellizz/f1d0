package io.github.fpellizz.f1d0.ui.cuddle

import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.Friend
import io.github.fpellizz.f1d0.core.model.PetAction
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.ui.common.UiText
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import javax.inject.Inject

/** What the speech bubble says (reaction to the last gesture). */
enum class Bubble { IDLE, PETTED, PLAY, SURPRISE, BALL, DISPLAY }

@HiltViewModel
class CuddleViewModel @Inject constructor(
    store: PairedPetStore,
    repository: PetRepository,
) : PetViewModel(store, repository) {

    private val _bubble = MutableStateFlow(Bubble.IDLE)
    val bubble: StateFlow<Bubble> = _bubble.asStateFlow()

    /** Friend to throw the ball to: a friend nearby (ux.md §3.3), else null (tile disabled). */
    private val _ballFriend = MutableStateFlow<Friend?>(null)
    val ballFriend: StateFlow<Friend?> = _ballFriend.asStateFlow()

    /** Bumped after each successful gesture: hearts / squish. */
    private val _petted = MutableStateFlow(0)
    val petted: StateFlow<Int> = _petted.asStateFlow()
    private val _bounced = MutableStateFlow(0)
    val bounced: StateFlow<Int> = _bounced.asStateFlow()

    init {
        viewModelScope.launch {
            pet.map { it?.id }.distinctUntilChanged().collect { id ->
                _ballFriend.value = null
                if (id != null) loadFriends(id)
            }
        }
        // friends come and go: look again every 30 s while the screen is open
        viewModelScope.launch {
            while (isActive) {
                delay(30_000)
                petId?.let { loadFriends(it) }
            }
        }
    }

    private suspend fun loadFriends(id: PetId) {
        repository.friends(id).onSuccess { info ->
            _ballFriend.value = info.list.filter { it.isFriend && it.near }.maxByOrNull { it.rssi }
        }
    }

    override suspend fun onRefresh(id: PetId) = loadFriends(id)

    private fun react(b: Bubble) {
        _bubble.value = b
        _bounced.value++
    }

    fun caress() = op(key = "pet", ok = UiText.of(R.string.dash_caress_toast), onSuccess = { _: Unit -> react(Bubble.PETTED); _petted.value++ }) {
        repository.perform(it, PetAction.Cuddle)
    }

    fun play() = op(key = "play", ok = UiText.of(R.string.toast_play), onSuccess = { _: Unit -> react(Bubble.PLAY) }) {
        repository.perform(it, PetAction.Play)
    }

    fun surprise() = op(key = "random", ok = UiText.of(R.string.toast_surprise), onSuccess = { _: Unit -> react(Bubble.SURPRISE) }) {
        repository.perform(it, PetAction.Surprise)
    }

    fun ball() {
        val f = _ballFriend.value ?: return
        op(key = "ball", ok = UiText.of(R.string.toast_ball, f.name), onSuccess = { _: Unit -> react(Bubble.BALL) }) {
            repository.throwBall(it, f.id)
        }
    }

    fun stats() = op(key = "stats", ok = UiText.of(R.string.toast_stats, petName ?: "F1d0"), onSuccess = { _: Unit -> react(Bubble.DISPLAY) }) {
        repository.perform(it, PetAction.ShowStats)
    }

    fun clock() = op(key = "clock", ok = UiText.of(R.string.toast_clock), onSuccess = { _: Unit -> react(Bubble.DISPLAY) }) {
        repository.perform(it, PetAction.ShowClock)
    }

    fun qr() = op(key = "qr", ok = UiText.of(R.string.toast_qr), onSuccess = { _: Unit -> react(Bubble.DISPLAY) }) {
        repository.perform(it, PetAction.ShowQr)
    }
}
