package io.github.fpellizz.f1d0.ui.settings

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.ConfigUpdate
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.Format
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.ui.common.UiText
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import javax.inject.Inject

@HiltViewModel
class NightViewModel @Inject constructor(store: PairedPetStore, repository: PetRepository) : PetViewModel(store, repository) {
    fun save(from: Int, to: Int, done: () -> Unit) = op<Unit>(
        key = "night", ok = UiText.of(R.string.set_night_saved), onSuccess = { done() },
    ) { id -> repository.updateConfig(id, ConfigUpdate(nightFrom = from, nightTo = to)) }
}

/** Night (ux.md §3.7): when the F1d0 goes to sleep and wakes up; same hour = no night. */
@Composable
fun NightScreen(onBack: () -> Unit) {
    val vm: NightViewModel = hiltViewModel()
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val reachable = state?.reachability != Reachability.UNREACHABLE
    val cfg = state?.status?.config
    F1d0Screen(
        title = stringResource(R.string.title_night), onBack = onBack, messages = vm.messages,
        banner = if (!reachable) ({ Banner(stringResource(R.string.err_unreachable, cfg?.name ?: pet?.name ?: "F1d0")) }) else null,
    ) {
        if (cfg == null) return@F1d0Screen
        var from by rememberSaveable { mutableIntStateOf(cfg.nightFrom) }
        var to by rememberSaveable { mutableIntStateOf(cfg.nightTo) }
        NightContent(from, to, { from = it }, { to = it }, enabled = reachable, saving = "night" in busy, onSave = { vm.save(from, to, onBack) })
    }
}

@Composable
internal fun NightContent(from: Int, to: Int, onFrom: (Int) -> Unit, onTo: (Int) -> Unit, enabled: Boolean, saving: Boolean, onSave: () -> Unit) {
    SectionCard {
        HourPicker(stringResource(R.string.set_night_from), from, onFrom, enabled)
        Box(Modifier.padding(vertical = 8.dp))
        HourPicker(stringResource(R.string.set_night_to), to, onTo, enabled)
        Text(
            if (from == to) stringResource(R.string.set_night_none) else stringResource(R.string.set_night_summary, Format.hour(from), Format.hour(to)),
            style = MaterialTheme.typography.titleSmall, color = F1d0Theme.colors.pet.petDeep, modifier = Modifier.padding(top = 14.dp),
        )
        Note(stringResource(R.string.set_night_help))
        Note(stringResource(R.string.set_night_info))
    }
    PillButton(stringResource(R.string.action_save), onSave, Modifier.fillMaxWidth(), style = PillStyle.PRIMARY, icon = F1d0Icons.Moon, enabled = enabled, busy = saving)
}

@Composable
private fun HourPicker(label: String, hour: Int, onChange: (Int) -> Unit, enabled: Boolean) {
    val c = F1d0Theme.colors
    Column(Modifier.fillMaxWidth().semantics(mergeDescendants = false) {}) {
        Text(label, style = MaterialTheme.typography.labelMedium, color = c.ink2, modifier = Modifier.padding(start = 4.dp, bottom = 4.dp))
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
            StepButton("−", stringResource(R.string.set_hour_earlier), enabled) { onChange((hour + 23) % 24) }
            Text(
                Format.hour(hour), style = MaterialTheme.typography.headlineMedium.copy(fontSize = 34.sp), color = c.ink,
                modifier = Modifier.semantics { contentDescription = "$label ${Format.hour(hour)}" },
            )
            StepButton("+", stringResource(R.string.set_hour_later), enabled) { onChange((hour + 1) % 24) }
        }
    }
}

@Composable
private fun StepButton(symbol: String, description: String, enabled: Boolean, onClick: () -> Unit) {
    val c = F1d0Theme.colors
    Box(
        Modifier.size(56.dp).alpha(if (enabled) 1f else .5f).clip(CircleShape).background(c.pet.petSoft)
            .clickable(enabled = enabled, role = Role.Button, onClick = onClick).semantics { contentDescription = description },
        contentAlignment = Alignment.Center,
    ) {
        Text(symbol, style = MaterialTheme.typography.headlineMedium.copy(fontSize = 28.sp), color = c.pet.petDeep)
    }
}

@Preview(showBackground = true, backgroundColor = 0xFFFFF1F6)
@Composable
private fun NightPreview() = F1d0Theme {
    Column(Modifier.padding(20.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
        NightContent(23, 7, {}, {}, enabled = true, saving = false, onSave = {})
    }
}
