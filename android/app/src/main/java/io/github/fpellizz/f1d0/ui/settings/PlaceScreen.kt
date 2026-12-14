package io.github.fpellizz.f1d0.ui.settings

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.ConfigUpdate
import io.github.fpellizz.f1d0.core.model.GeoPoint
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.ui.common.UiText
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.F1d0TextField
import io.github.fpellizz.f1d0.ui.components.GroupTitle
import io.github.fpellizz.f1d0.ui.components.ListGroup
import io.github.fpellizz.f1d0.ui.components.ListRow
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import java.util.Locale
import javax.inject.Inject

data class PlaceSearchState(
    val searching: Boolean = false,
    val results: List<GeoResult> = emptyList(),
    /** String resource of an inline error, or null. */
    val error: Int? = null,
    val searched: Boolean = false,
)

@HiltViewModel
class PlaceViewModel @Inject constructor(store: PairedPetStore, repository: PetRepository) : PetViewModel(store, repository) {
    private val _search = MutableStateFlow(PlaceSearchState())
    val search: StateFlow<PlaceSearchState> = _search

    fun search(query: String, language: String) {
        val q = query.trim()
        if (q.length < 2) return
        _search.value = PlaceSearchState(searching = true)
        viewModelScope.launch {
            GeocodingClient.search(q, language)
                .onSuccess { r -> _search.update { PlaceSearchState(results = r, error = if (r.isEmpty()) R.string.set_place_not_found else null, searched = true) } }
                .onFailure { _search.update { PlaceSearchState(error = R.string.set_place_search_failed, searched = true) } }
        }
    }

    fun save(place: String, location: GeoPoint?, timezone: String, done: () -> Unit) = op<Unit>(
        key = "place", ok = UiText.of(R.string.set_place_saved), onSuccess = { done() },
    ) { id ->
        repository.updateConfig(id, ConfigUpdate(place = place.take(31), location = location, timezone = timezone.ifBlank { null }))
    }

    fun clear(done: () -> Unit) = op<Unit>(
        key = "clear", ok = UiText.of(R.string.set_place_cleared), onSuccess = { done() },
    ) { id -> repository.updateConfig(id, ConfigUpdate(place = "", clearLocation = true)) }
}

/** Place and time zone (ux.md §3.7): city search from the phone, lat/lon, POSIX time zone. */
@Composable
fun PlaceScreen(onBack: () -> Unit) {
    val vm: PlaceViewModel = hiltViewModel()
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val search by vm.search.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val reachable = state?.reachability != Reachability.UNREACHABLE
    val cfg = state?.status?.config
    val context = LocalContext.current
    val focus = LocalFocusManager.current
    val lang = if (LocalConfiguration.current.locales[0].language == "it") "it" else "en"

    F1d0Screen(
        title = stringResource(R.string.title_place), onBack = onBack, messages = vm.messages,
        banner = if (!reachable) ({ Banner(stringResource(R.string.err_unreachable, cfg?.name ?: pet?.name ?: "F1d0")) }) else null,
    ) {
        if (cfg == null) return@F1d0Screen
        var query by rememberSaveable { mutableStateOf("") }
        var placeName by rememberSaveable { mutableStateOf(cfg.place) }
        var lat by rememberSaveable { mutableStateOf(cfg.location?.let { "%.4f".format(Locale.US, it.lat) } ?: "") }
        var lon by rememberSaveable { mutableStateOf(cfg.location?.let { "%.4f".format(Locale.US, it.lon) } ?: "") }
        var tz by rememberSaveable { mutableStateOf(cfg.timezone) }
        var advanced by rememberSaveable { mutableStateOf(TZ_PRESETS.none { it.posix == cfg.timezone }) }
        var coordsError by remember { mutableStateOf(false) }

        SectionCard(title = stringResource(R.string.set_place_search), icon = F1d0Icons.Search) {
            F1d0TextField(
                label = stringResource(R.string.set_place_search), value = query, onValueChange = { query = it },
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search),
                keyboardActions = KeyboardActions(onSearch = { focus.clearFocus(); vm.search(query, lang) }),
            )
            PillButton(
                stringResource(R.string.set_place_search_btn), { focus.clearFocus(); vm.search(query, lang) },
                Modifier.padding(top = 10.dp).fillMaxWidth(), icon = F1d0Icons.Search, busy = search.searching, enabled = query.trim().length >= 2,
            )
            search.error?.let { Note(stringResource(it), color = F1d0Theme.colors.danger) }
            if (search.results.isNotEmpty()) {
                ListGroup(Modifier.padding(top = 10.dp), background = F1d0Theme.colors.background) {
                    search.results.forEachIndexed { i, r ->
                        ListRow(
                            title = r.label, divider = i > 0, icon = F1d0Icons.Pin,
                            onClick = {
                                placeName = r.name.take(31)
                                lat = "%.4f".format(Locale.US, r.lat)
                                lon = "%.4f".format(Locale.US, r.lon)
                                presetForIana(r.ianaZone)?.let { tz = it; advanced = TZ_PRESETS.none { p -> p.posix == it } }
                                coordsError = false
                            },
                        )
                    }
                }
            }
        }

        SectionCard(title = stringResource(R.string.title_place), icon = F1d0Icons.Pin) {
            F1d0TextField(stringResource(R.string.set_place_name), placeName, { placeName = it.take(31) })
            Row(Modifier.padding(top = 10.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                F1d0TextField(
                    stringResource(R.string.set_place_lat), lat, { lat = it; coordsError = false }, Modifier.weight(1f),
                    isError = coordsError, keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal),
                )
                F1d0TextField(
                    stringResource(R.string.set_place_lon), lon, { lon = it; coordsError = false }, Modifier.weight(1f),
                    isError = coordsError, keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal),
                )
            }
            if (coordsError) Note(stringResource(R.string.set_place_coords_bad), color = F1d0Theme.colors.danger)
            Note(stringResource(R.string.set_place_note))
        }

        GroupTitle(stringResource(R.string.set_tz_title))
        ListGroup {
            TZ_PRESETS.forEachIndexed { i, p ->
                ListRow(
                    title = stringResource(p.label), divider = i > 0, onClick = { tz = p.posix },
                    trailing = { if (tz == p.posix) Icon(F1d0Icons.Check, null, Modifier.size(22.dp), tint = F1d0Theme.colors.pet.petDeep) },
                )
            }
            ListRow(
                title = stringResource(R.string.set_tz_advanced), onClick = { advanced = !advanced },
                trailing = { Icon(if (advanced) F1d0Icons.Up else F1d0Icons.ChevronDown, null, Modifier.size(20.dp), tint = F1d0Theme.colors.ink2) },
                below = if (advanced) ({
                    F1d0TextField(stringResource(R.string.set_tz_posix), tz, { tz = it.trim() }, Modifier.padding(top = 8.dp, bottom = 6.dp))
                }) else null,
            )
        }

        PillButton(
            stringResource(R.string.action_save),
            {
                focus.clearFocus()
                val la = lat.trim().replace(',', '.').toDoubleOrNull()
                val lo = lon.trim().replace(',', '.').toDoubleOrNull()
                val any = lat.isNotBlank() || lon.isNotBlank()
                if (any && (la == null || lo == null || la !in -90.0..90.0 || lo !in -180.0..180.0)) {
                    coordsError = true
                } else {
                    vm.save(placeName, if (la != null && lo != null) GeoPoint(la, lo) else null, tz, onBack)
                }
            },
            Modifier.fillMaxWidth(), style = PillStyle.PRIMARY, enabled = reachable, busy = "place" in busy,
        )
        if (cfg.location != null || cfg.place.isNotBlank()) {
            PillButton(stringResource(R.string.set_place_clear), { vm.clear(onBack) }, Modifier.fillMaxWidth(), style = PillStyle.DANGER, icon = F1d0Icons.Trash, enabled = reachable, busy = "clear" in busy)
        }
    }
}
