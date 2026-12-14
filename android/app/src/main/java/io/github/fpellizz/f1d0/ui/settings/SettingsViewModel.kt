package io.github.fpellizz.f1d0.ui.settings

import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.ConfigUpdate
import io.github.fpellizz.f1d0.core.model.DisplayLanguage
import io.github.fpellizz.f1d0.core.model.FriendsInfo
import io.github.fpellizz.f1d0.core.model.PetConfig
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.SavedNetworks
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.ui.common.UiText
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import javax.inject.Inject

/** Mirror of `net_set_hostname` (lower case, non-alphanumeric → `-`), used to preview `luna.local`. */
internal fun hostOf(name: String): String {
    val h = name.lowercase().map { if (it in 'a'..'z' || it in '0'..'9') it else '-' }.joinToString("")
        .trim('-').replace(Regex("-+"), "-")
    return h.take(31).ifEmpty { "f1d0" }
}

/** Same rule as `config_post` in web.c: a colour whose brightest channel is below 0x90 is scaled up. */
internal fun brightenRgb(rgb: Int): Int {
    var r = rgb shr 16 and 0xFF
    var g = rgb shr 8 and 0xFF
    var b = rgb and 0xFF
    val mx = maxOf(r, g, b)
    if (mx < 0x90) {
        r = if (mx > 0) r * 0x90 / mx else 0x90
        g = if (mx > 0) g * 0x90 / mx else 0x90
        b = if (mx > 0) b * 0x90 / mx else 0x90
    }
    return (r shl 16) or (g shl 8) or b
}

/** Name rules of the board: printable ASCII, 1..23 characters. */
internal fun nameError(name: String): Int? = when {
    name.isBlank() -> R.string.set_name_err_empty
    name.length > 23 -> R.string.set_name_err_len
    name.any { it.code !in 0x20..0x7E } -> R.string.err_name_ascii
    else -> null
}

// ---- optimistic overrides (a ConfigUpdate holding only the not-yet-confirmed fields) ----

private fun ConfigUpdate.merge(u: ConfigUpdate) = copy(
    name = u.name ?: name, sex = u.sex ?: sex, animal = u.animal ?: animal, color = u.color ?: color,
    brightness = u.brightness ?: brightness, infoAuto = u.infoAuto ?: infoAuto, ledOn = u.ledOn ?: ledOn,
    ledNight = u.ledNight ?: ledNight, displayLanguage = u.displayLanguage ?: displayLanguage,
)

/** Drop the fields of this override that still hold the value of [u] (a newer change stays). */
private fun ConfigUpdate.without(u: ConfigUpdate) = copy(
    name = name.takeUnless { it == u.name }, sex = sex.takeUnless { it == u.sex }, animal = animal.takeUnless { it == u.animal },
    color = color.takeUnless { it == u.color }, brightness = brightness.takeUnless { it == u.brightness },
    infoAuto = infoAuto.takeUnless { it == u.infoAuto }, ledOn = ledOn.takeUnless { it == u.ledOn },
    ledNight = ledNight.takeUnless { it == u.ledNight }, displayLanguage = displayLanguage.takeUnless { it == u.displayLanguage },
)

private fun PetConfig.withOverride(o: ConfigUpdate) = copy(
    name = o.name ?: name, sex = o.sex ?: sex, animal = o.animal ?: animal, color = o.color ?: color,
    brightness = o.brightness ?: brightness, infoAuto = o.infoAuto ?: infoAuto, ledOn = o.ledOn ?: ledOn,
    ledNight = o.ledNight ?: ledNight, displayLanguage = o.displayLanguage ?: displayLanguage,
)

@HiltViewModel
class SettingsViewModel @Inject constructor(
    store: PairedPetStore,
    repository: PetRepository,
) : PetViewModel(store, repository) {

    private val overrides = MutableStateFlow(ConfigUpdate())

    /** Board config with the not-yet-confirmed changes applied (optimistic UI). */
    val config: StateFlow<PetConfig?> = combine(petState, overrides) { s, o -> s?.status?.config?.withOverride(o) }
        .stateIn(viewModelScope, SharingStarted.WhileSubscribed(5_000), null)

    private val _friends = MutableStateFlow<FriendsInfo?>(null)
    val friends: StateFlow<FriendsInfo?> = _friends

    /** Paired pets, to recognise friends that are also yours. */
    val pairedPets: StateFlow<List<io.github.fpellizz.f1d0.core.model.PairedPet>> = store.pets
        .stateIn(viewModelScope, SharingStarted.WhileSubscribed(5_000), emptyList())

    private val _saved = MutableStateFlow<SavedNetworks?>(null)
    val saved: StateFlow<SavedNetworks?> = _saved

    init {
        // Drop the overrides the board has confirmed.
        viewModelScope.launch {
            petState.collect { s ->
                val cfg = s?.status?.config ?: return@collect
                overrides.update { o ->
                    o.without(ConfigUpdate(
                        name = cfg.name, sex = cfg.sex, animal = cfg.animal, color = cfg.color, brightness = cfg.brightness,
                        infoAuto = cfg.infoAuto, ledOn = cfg.ledOn, ledNight = cfg.ledNight, displayLanguage = cfg.displayLanguage,
                    ))
                }
            }
        }
        viewModelScope.launch { pet.map { it?.id }.filterNotNull().distinctUntilChanged().collect { loadExtras(it) } }
    }

    override suspend fun onRefresh(id: PetId) = loadExtras(id)

    private suspend fun loadExtras(id: PetId) {
        repository.friends(id).onSuccess { _friends.value = it }
        repository.savedNetworks(id).onSuccess { _saved.value = it }
    }

    private fun change(u: ConfigUpdate, key: String, ok: UiText? = null) {
        overrides.update { it.merge(u) }
        op<Unit>(
            key = key, ok = ok,
            onFailure = { e ->
                overrides.update { it.without(u) }
                message(io.github.fpellizz.f1d0.ui.common.errorText(e, petName))
            },
            onSuccess = { viewModelScope.launch { delay(8_000); overrides.update { o -> o.without(u) } } },
        ) { id -> repository.updateConfig(id, u) }
    }

    fun setName(name: String) = change(ConfigUpdate(name = name), "name", UiText.of(R.string.set_saved))
    fun setSex(sex: PetSex) = change(ConfigUpdate(sex = sex), "sex")
    fun setAnimal(animal: Animal) = change(ConfigUpdate(animal = animal), "animal")
    fun setColor(rgb: Int) = change(ConfigUpdate(color = brightenRgb(rgb and 0xFFFFFF)), "color")
    fun setBrightness(percent: Int) = change(ConfigUpdate(brightness = percent.coerceIn(5, 100)), "brightness")
    fun setInfoAuto(on: Boolean) = change(ConfigUpdate(infoAuto = on), "infoAuto")
    fun setLedOn(on: Boolean) = change(ConfigUpdate(ledOn = on), "ledOn")
    fun setLedNight(on: Boolean) = change(ConfigUpdate(ledNight = on), "ledNight")
    fun setDisplayLanguage(l: DisplayLanguage) = change(ConfigUpdate(displayLanguage = l), "lang")
}
