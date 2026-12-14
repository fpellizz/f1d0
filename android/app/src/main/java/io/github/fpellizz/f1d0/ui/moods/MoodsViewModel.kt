package io.github.fpellizz.f1d0.ui.moods

import android.content.Context
import dagger.hilt.android.lifecycle.HiltViewModel
import dagger.hilt.android.qualifiers.ApplicationContext
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.MoodDuration
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.ui.common.UiText
import io.github.fpellizz.f1d0.ui.common.labelRes
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import javax.inject.Inject

@HiltViewModel
class MoodsViewModel @Inject constructor(
    store: PairedPetStore,
    repository: PetRepository,
    @param:ApplicationContext context: Context,
) : PetViewModel(store, repository) {

    /** The duration segmented control remembers the last choice (ux.md §3.4); app-local. */
    private val prefs = context.getSharedPreferences("ui", Context.MODE_PRIVATE)

    private val _duration = MutableStateFlow(
        MoodDuration.entries.firstOrNull { it.name == prefs.getString(KEY_DURATION, null) } ?: MoodDuration.ONE_MINUTE,
    )
    val duration: StateFlow<MoodDuration> = _duration.asStateFlow()

    fun setDuration(d: MoodDuration) {
        _duration.value = d
        prefs.edit().putString(KEY_DURATION, d.name).apply()
    }

    fun setMood(mood: Mood) {
        val sex = status?.config?.sex ?: PetSex.UNSET
        val text = UiText.of(R.string.moods_toast, petName ?: "F1d0", UiText.of(mood.labelRes(sex)))
        op(key = mood.id, ok = text) { repository.setMood(it, mood, _duration.value) }
    }

    fun auto() = op(key = "auto", ok = UiText.of(R.string.moods_toast_auto)) { repository.setMood(it, null) }

    private companion object {
        const val KEY_DURATION = "mood_duration"
    }
}
