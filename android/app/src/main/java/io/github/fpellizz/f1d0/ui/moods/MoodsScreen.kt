package io.github.fpellizz.f1d0.ui.moods

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.fake.FakeData
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.MoodDuration
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.MOOD_GRID
import io.github.fpellizz.f1d0.ui.common.labelRes
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.Lead
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.PetPortrait
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.components.Segmented
import io.github.fpellizz.f1d0.ui.components.SelectableTile
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme

/**
 * Stati d'animo (ux.md §3.4, mockup `#moods`): 3×3 grid of illustrated moods (labels agree with
 * the pet's sex), duration segmented control (remembered), "Auto: decide Luna".
 */
@Composable
fun MoodsScreen(onBack: () -> Unit, vm: MoodsViewModel = hiltViewModel()) {
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val duration by vm.duration.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val status = state?.status
    val name = status?.config?.name ?: pet?.name.orEmpty()
    val offline = state?.reachability == Reachability.UNREACHABLE

    F1d0Screen(
        title = stringResource(R.string.title_moods), onBack = onBack, messages = vm.messages,
        banner = if (offline) {
            { Banner(stringResource(R.string.err_unreachable, name), actionLabel = stringResource(R.string.action_retry), onAction = vm::refresh) }
        } else null,
    ) {
        MoodsBody(
            name = name,
            animal = status?.config?.animal ?: pet?.animal ?: Animal.CAT,
            sex = status?.config?.sex ?: PetSex.UNSET,
            current = status?.mood,
            manual = status?.isManualMood == true,
            duration = duration,
            enabled = !offline,
            autoBusy = "auto" in busy,
            onMood = vm::setMood, onDuration = vm::setDuration, onAuto = vm::auto,
        )
    }
}

@Composable
private fun MoodsBody(
    name: String,
    animal: Animal,
    sex: PetSex,
    current: Mood?,
    manual: Boolean,
    duration: MoodDuration,
    enabled: Boolean,
    autoBusy: Boolean,
    onMood: (Mood) -> Unit,
    onDuration: (MoodDuration) -> Unit,
    onAuto: () -> Unit,
) {
    val c = F1d0Theme.colors
    Lead(stringResource(if (sex == PetSex.FEMALE) R.string.moods_lead_f else R.string.moods_lead_m, name))
    val cols = if (LocalConfiguration.current.fontScale >= 1.6f) 2 else 3
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        MOOD_GRID.chunked(cols).forEach { row ->
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                row.forEach { m ->
                    SelectableTile(
                        selected = m == current, enabled = enabled, onClick = { onMood(m) },
                        modifier = Modifier.weight(1f).heightIn(min = 112.dp),
                    ) {
                        PetPortrait(animal, m, Modifier.size(76.dp))
                        Text(
                            stringResource(m.labelRes(sex)), style = MaterialTheme.typography.labelMedium.copy(fontSize = 13.5.sp),
                            color = c.ink, textAlign = TextAlign.Center,
                        )
                    }
                }
                repeat(cols - row.size) { Spacer(Modifier.weight(1f)) }
            }
        }
    }
    SectionCard(title = stringResource(R.string.moods_duration), icon = F1d0Icons.Clock) {
        Segmented(
            options = listOf(
                MoodDuration.TEN_SECONDS to stringResource(R.string.moods_dur_10s),
                MoodDuration.ONE_MINUTE to stringResource(R.string.moods_dur_1m),
                MoodDuration.UNTIL_AUTO to stringResource(R.string.moods_dur_until),
            ),
            selected = duration, onSelect = onDuration,
            modifier = Modifier.padding(top = 2.dp),
        )
    }
    PillButton(
        stringResource(R.string.moods_auto, name), onAuto, Modifier.fillMaxWidth(),
        style = if (manual) PillStyle.PRIMARY else PillStyle.SOFT, icon = F1d0Icons.Auto, enabled = enabled, busy = autoBusy,
    )
    if (manual) Note(stringResource(R.string.moods_manual_note), Modifier.padding(horizontal = 4.dp))
}

@Preview(widthDp = 390, heightDp = 860, showBackground = true, backgroundColor = 0xFFFFF1F6)
@Composable
private fun MoodsPreview() {
    F1d0Theme(petColor = FakeData.LUNA_COLOR) {
        Column(Modifier.padding(20.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            MoodsBody("Luna", Animal.CAT, PetSex.FEMALE, Mood.HAPPY, false, MoodDuration.ONE_MINUTE, true, false, {}, {}, {})
        }
    }
}
