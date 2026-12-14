package io.github.fpellizz.f1d0.ui.dashboard

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.Format
import io.github.fpellizz.f1d0.ui.common.labelRes
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.PetPortrait
import io.github.fpellizz.f1d0.ui.theme.F1d0Shapes
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import io.github.fpellizz.f1d0.ui.theme.PetColors

/** Bottom sheet "I tuoi F1d0" (mockup `.sheet`): one row per paired pet + "Aggiungi un F1d0". */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun PetSwitcherSheet(
    entries: List<PetEntry>,
    selected: PetId?,
    onPick: (PetEntry) -> Unit,
    onAdd: () -> Unit,
    onDismiss: () -> Unit,
) {
    val c = F1d0Theme.colors
    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
        shape = F1d0Shapes.Sheet,
        containerColor = c.surface,
        dragHandle = { Box(Modifier.padding(top = 10.dp, bottom = 14.dp).size(44.dp, 5.dp).clip(RoundedCornerShape(3.dp)).background(c.line)) },
    ) {
        Column(Modifier.padding(horizontal = 20.dp).navigationBarsPadding().padding(bottom = 18.dp)) {
            Text(stringResource(R.string.sheet_title), style = MaterialTheme.typography.titleLarge.copy(fontSize = 19.sp), color = c.ink, modifier = Modifier.padding(bottom = 10.dp))
            entries.forEach { e -> PetRow(e, e.pet.id == selected) { onPick(e) } }
            SheetRow(
                avatar = {
                    Box(
                        Modifier.size(56.dp).drawBehind {
                            drawCircle(c.pet.pet, style = Stroke(2.5.dp.toPx(), pathEffect = PathEffect.dashPathEffect(floatArrayOf(6.dp.toPx(), 4.dp.toPx()))))
                        },
                        contentAlignment = Alignment.Center,
                    ) { Icon(F1d0Icons.Plus, null, Modifier.size(24.dp), tint = c.pet.petDeep) }
                },
                title = stringResource(R.string.sheet_add), sub = stringResource(R.string.sheet_add_sub), current = false, onClick = onAdd,
            )
        }
    }
}

@Composable
private fun PetRow(e: PetEntry, current: Boolean, onClick: () -> Unit) {
    val ctx = LocalContext.current
    val s = e.state?.status
    val name = s?.config?.name ?: e.pet.name
    val animal = s?.config?.animal ?: e.pet.animal
    val sex = s?.config?.sex ?: PetSex.UNSET
    val ring = PetColors.from(s?.config?.color ?: e.pet.color).pet
    val reach = when (e.state?.reachability) {
        Reachability.REACHABLE -> stringResource(R.string.sheet_reach_ok)
        Reachability.UNREACHABLE -> e.state.lastContactMillis?.let { stringResource(R.string.sheet_reach_down_for, Format.duration(ctx, (System.currentTimeMillis() - it) / 1000)) }
            ?: stringResource(R.string.sheet_reach_down)
        else -> stringResource(R.string.sheet_reach_unknown)
    }
    val kind = stringResource(animal.labelRes(sex))
    val sub = if (s != null && e.state.reachability == Reachability.REACHABLE) {
        stringResource(R.string.sheet_row_mood, kind, reach, stringResource(s.mood.labelRes(sex)).lowercase())
    } else stringResource(R.string.sheet_row, kind, reach)
    SheetRow(
        avatar = {
            Box(
                Modifier.size(56.dp).drawBehind { drawCircle(ring, radius = size.minDimension / 2) }.padding(3.dp).clip(CircleShape).background(Color.White),
            ) { PetPortrait(animal, Mood.IDLE, Modifier.size(50.dp)) }
        },
        title = name, sub = sub, current = current, onClick = onClick,
    )
}

@Composable
private fun SheetRow(avatar: @Composable () -> Unit, title: String, sub: String, current: Boolean, onClick: () -> Unit) {
    val c = F1d0Theme.colors
    Row(
        Modifier
            .fillMaxWidth()
            .heightIn(min = 72.dp)
            .clip(RoundedCornerShape(20.dp))
            .background(if (current) c.pet.petSoft else Color.Transparent)
            .then(if (current) Modifier.border(0.dp, Color.Transparent, RoundedCornerShape(20.dp)) else Modifier)
            .clickable(role = Role.Button, onClick = onClick)
            .semantics(mergeDescendants = true) { selected = current }
            .padding(10.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        avatar()
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.titleMedium, color = c.ink)
            Text(sub, style = MaterialTheme.typography.bodySmall.copy(fontSize = 13.5.sp), color = c.ink2)
        }
    }
}
