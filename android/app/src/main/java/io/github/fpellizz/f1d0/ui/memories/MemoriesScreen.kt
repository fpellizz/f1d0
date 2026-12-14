package io.github.fpellizz.f1d0.ui.memories

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.fake.FakeData
import io.github.fpellizz.f1d0.core.model.DiaryEntry
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.PetStatus
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.FirmwareText
import io.github.fpellizz.f1d0.ui.common.Format
import io.github.fpellizz.f1d0.ui.common.UiText
import io.github.fpellizz.f1d0.ui.common.axes
import io.github.fpellizz.f1d0.ui.common.characterText
import io.github.fpellizz.f1d0.ui.common.labelRes
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.theme.F1d0TextStyles
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme

/**
 * Ricordi (ux.md §3.6, mockup `#memories`): six counters, the character (4 fixed sliders drawn
 * at birth), the diary (24 entries, milestones in the pet colour, firmware texts translated).
 */
@Composable
fun MemoriesScreen(onBack: () -> Unit, vm: MemoriesViewModel = hiltViewModel()) {
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val diary by vm.diary.collectAsStateWithLifecycle()
    val refreshing by vm.refreshing.collectAsStateWithLifecycle()
    val status = state?.status
    val name = status?.config?.name ?: pet?.name.orEmpty()
    val offline = state?.reachability == Reachability.UNREACHABLE

    F1d0Screen(
        title = stringResource(R.string.memories_title, name), onBack = onBack, messages = vm.messages,
        refreshing = refreshing, onRefresh = vm::refresh,
        banner = if (offline) {
            { Banner(stringResource(R.string.err_unreachable, name), actionLabel = stringResource(R.string.action_retry), onAction = vm::refresh) }
        } else null,
    ) {
        MemoriesBody(status, diary)
    }
}

@Composable
private fun MemoriesBody(status: PetStatus?, diary: List<DiaryEntry>?) {
    val ctx = LocalContext.current
    val c = F1d0Theme.colors
    if (status != null) {
        val m = status.memories
        val sex = status.config.sex
        val stats = listOf(
            "${status.life.ageDays}" to stringResource(R.string.mem_days),
            "${m.pets}" to stringResource(R.string.mem_pets),
            "${m.plays}" to stringResource(R.string.mem_plays),
            "${m.farts}" to stringResource(R.string.mem_farts),
            "${m.arrivals}" to stringResource(R.string.mem_arrivals),
            (if (m.longestAwaySeconds > 0) Format.duration(ctx, m.longestAwaySeconds) else "–") to stringResource(R.string.mem_away),
        )
        val cols = if (LocalConfiguration.current.fontScale >= 1.6f) 2 else 3
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            stats.chunked(cols).forEach { row ->
                Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    row.forEach { (v, label) -> Stat(v, label, Modifier.weight(1f)) }
                    repeat(cols - row.size) { Spacer(Modifier.weight(1f)) }
                }
            }
        }
        // born / stage line
        val stage = stringResource(status.life.stage.labelRes(sex))
        status.life.bornEpochSeconds?.let { born ->
            Note(
                stringResource(if (sex == PetSex.FEMALE) R.string.mem_born_f else R.string.mem_born_m, Format.date(ctx, born), stage),
                Modifier.padding(horizontal = 4.dp).padding(top = 0.dp),
            )
        }

        SectionCard(title = stringResource(R.string.mem_character), icon = F1d0Icons.Paw) {
            status.life.traits.axes(sex).forEach { a ->
                val low = stringResource(a.low)
                val high = stringResource(a.high)
                TraitRow(low, high, a.value, stringResource(R.string.trait_a11y, low, high, a.value))
            }
            Note(stringResource(R.string.mem_character_short, characterText(ctx, status.life.traits, sex)))
            Note(stringResource(R.string.mem_character_note), Modifier.padding(top = 0.dp))
        }
    }

    SectionCard(title = stringResource(R.string.mem_diary), icon = F1d0Icons.Book) {
        when {
            diary == null -> Box(Modifier.fillMaxWidth().padding(12.dp), contentAlignment = Alignment.Center) {
                CircularProgressIndicator(Modifier.size(28.dp), color = c.pet.petDeep, strokeWidth = 3.dp)
            }
            diary.isEmpty() -> Text(stringResource(R.string.mem_diary_empty), style = MaterialTheme.typography.bodyMedium, color = c.ink2)
            else -> diary.forEachIndexed { i, e -> DiaryRow(e, first = i == 0) }
        }
    }
}

/** `.stat`: big pet-deep number + small label. */
@Composable
private fun Stat(value: String, label: String, modifier: Modifier) {
    Column(
        modifier.clip(RoundedCornerShape(22.dp)).background(F1d0Theme.colors.surface).padding(horizontal = 8.dp, vertical = 12.dp)
            .semantics(mergeDescendants = true) {},
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Text(value, style = F1d0TextStyles.Counter, color = F1d0Theme.colors.pet.petDeep, maxLines = 1)
        Text(label, style = MaterialTheme.typography.labelSmall.copy(fontSize = 12.5.sp), color = F1d0Theme.colors.ink2, textAlign = TextAlign.Center)
    }
}

/** `.trait`: low label · track with a pet-deep knob (white 3 dp border) · high label. Read-only. */
@Composable
private fun TraitRow(low: String, high: String, value: Int, a11y: String) {
    val c = F1d0Theme.colors
    Row(
        Modifier.fillMaxWidth().padding(vertical = 8.dp).clearAndSetSemantics { contentDescription = a11y },
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        val label = MaterialTheme.typography.labelSmall.copy(fontSize = 12.5.sp)
        Text(low, style = label, color = c.ink2, modifier = Modifier.width(96.dp))
        BoxWithConstraints(Modifier.weight(1f).height(18.dp), contentAlignment = Alignment.CenterStart) {
            Box(Modifier.fillMaxWidth().height(10.dp).clip(RoundedCornerShape(5.dp)).background(c.background))
            val x = maxWidth * (value.coerceIn(0, 100) / 100f) - 9.dp
            Box(
                Modifier.offset(x = x.coerceIn(0.dp, maxWidth - 18.dp)).size(18.dp).clip(CircleShape).background(c.pet.petDeep)
                    .border(3.dp, Color.White, CircleShape),
            )
        }
        Text(high, style = label, color = c.ink2, textAlign = TextAlign.End, modifier = Modifier.width(96.dp))
    }
}

/** `.diary li`: time column (62 dp) + text; milestones in pet-deep 900. */
@Composable
private fun DiaryRow(e: DiaryEntry, first: Boolean) {
    val ctx = LocalContext.current
    val c = F1d0Theme.colors
    val milestone = FirmwareText.isMilestone(e.text)
    val line = c.line
    Row(
        Modifier
            .fillMaxWidth()
            .then(if (!first) Modifier.drawBehind { drawLine(line, Offset(0f, 0f), Offset(size.width, 0f), 1.5.dp.toPx()) } else Modifier)
            .padding(vertical = 10.dp)
            .semantics(mergeDescendants = true) {},
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        Text(
            Format.diaryTime(ctx, e.epochSeconds),
            style = MaterialTheme.typography.labelSmall.copy(fontSize = 12.5.sp), color = c.ink2,
            modifier = Modifier.width(62.dp).padding(top = 1.dp),
        )
        Text(
            UiText.Firmware(e.text).resolve(ctx),
            style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight(if (milestone) 900 else 700)),
            color = if (milestone) c.pet.petDeep else c.ink,
            modifier = Modifier.weight(1f),
        )
    }
}

@Preview(widthDp = 390, heightDp = 1100, showBackground = true, backgroundColor = 0xFFFFF1F6)
@Composable
private fun MemoriesPreview() {
    F1d0Theme(petColor = FakeData.LUNA_COLOR) {
        Column(Modifier.padding(20.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            MemoriesBody(FakeData.lunaStatus(), FakeData.lunaDiary)
        }
    }
}
