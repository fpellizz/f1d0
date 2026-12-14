package io.github.fpellizz.f1d0.ui.scenes

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.ripple
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.scale
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.fake.FakeData
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.core.model.Scene
import io.github.fpellizz.f1d0.ui.common.SCENE_GROUPS
import io.github.fpellizz.f1d0.ui.common.labelRes
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.GroupTitle
import io.github.fpellizz.f1d0.ui.components.Lead
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme

/**
 * Animazioni (ux.md §3.5, mockup `#anims`): "Sorprendimi" on top, the 17 scenes grouped by tone
 * with their icons. Asleep / forced mood → banner (with a direct "Auto" button).
 */
@Composable
fun ScenesScreen(onBack: () -> Unit, vm: ScenesViewModel = hiltViewModel()) {
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val playing by vm.playing.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val status = state?.status
    val name = status?.config?.name ?: pet?.name.orEmpty()
    val sex = status?.config?.sex ?: PetSex.UNSET
    val offline = state?.reachability == Reachability.UNREACHABLE

    F1d0Screen(
        title = stringResource(R.string.title_scenes), onBack = onBack, messages = vm.messages,
        banner = when {
            offline -> { { Banner(stringResource(R.string.err_unreachable, name), actionLabel = stringResource(R.string.action_retry), onAction = vm::refresh) } }
            status?.asleep == true || status?.napping == true -> {
                { Banner(stringResource(if (sex == PetSex.FEMALE) R.string.scenes_asleep_banner_f else R.string.scenes_asleep_banner, name), icon = F1d0Icons.Moon) }
            }
            status?.isManualMood == true -> {
                { Banner(stringResource(R.string.scenes_manual_banner), icon = F1d0Icons.Face, actionLabel = stringResource(R.string.action_auto), onAction = vm::auto) }
            }
            else -> null
        },
    ) {
        ScenesBody(name, sex, playing, busy, enabled = !offline, onSurprise = vm::surprise, onScene = vm::play)
    }
}

@Composable
private fun ScenesBody(
    name: String,
    sex: PetSex,
    playing: Scene?,
    busy: Set<String>,
    enabled: Boolean,
    onSurprise: () -> Unit,
    onScene: (Scene) -> Unit,
) {
    Lead(stringResource(if (sex == PetSex.FEMALE) R.string.scenes_lead_f else R.string.scenes_lead_m, name))
    SurpriseButton(enabled = enabled, busy = "random" in busy, onClick = onSurprise)
    val cols = if (LocalConfiguration.current.fontScale >= 1.6f) 2 else 3
    SCENE_GROUPS.forEach { (group, scenes) ->
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            GroupTitle(stringResource(group.labelRes()), Modifier.padding(top = 4.dp))
            scenes.chunked(cols).forEach { row ->
                Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    row.forEach { s -> SceneTile(s, s == playing, s.actionId in busy, enabled, { onScene(s) }, Modifier.weight(1f)) }
                    repeat(cols - row.size) { Spacer(Modifier.weight(1f)) }
                }
            }
        }
    }
}

/** `.surprise`: yellow 72 dp pill with the dice. */
@Composable
private fun SurpriseButton(enabled: Boolean, busy: Boolean, onClick: () -> Unit) {
    val fg = Color(0xFF6B4A00)
    Row(
        Modifier
            .fillMaxWidth()
            .heightIn(min = 72.dp)
            .clip(RoundedCornerShape(24.dp))
            .background(Color(0xFFFFF1C7))
            .clickable(enabled = enabled && !busy, role = Role.Button, onClick = onClick)
            .alpha(if (enabled) 1f else .5f)
            .semantics(mergeDescendants = true) {}
            .padding(horizontal = 18.dp, vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        if (busy) CircularProgressIndicator(Modifier.size(32.dp), color = fg, strokeWidth = 3.dp)
        else Icon(F1d0Icons.Dice, null, Modifier.size(40.dp), tint = fg)
        Text(stringResource(R.string.scenes_surprise), style = MaterialTheme.typography.titleMedium, color = fg, modifier = Modifier.weight(1f))
        Text(stringResource(R.string.scenes_surprise_sub), style = MaterialTheme.typography.bodySmall.copy(fontSize = 13.sp, fontWeight = FontWeight(700)), color = fg.copy(alpha = .8f), textAlign = TextAlign.End)
    }
}

/** `.scene`: 96 dp white tile, icon 34 dp + label; "in onda" = pet-deep with white content. */
@Composable
private fun SceneTile(scene: Scene, playing: Boolean, busy: Boolean, enabled: Boolean, onClick: () -> Unit, modifier: Modifier) {
    val c = F1d0Theme.colors
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val fg = if (playing) Color.White else c.ink
    val playingText = stringResource(R.string.scenes_playing_a11y)
    Column(
        modifier
            .scale(if (pressed) .95f else 1f)
            .heightIn(min = 96.dp)
            .clip(RoundedCornerShape(22.dp))
            .background(if (playing) c.pet.petDeep else c.surface)
            .clickable(interactionSource = interaction, indication = ripple(), enabled = enabled && !busy, role = Role.Button, onClick = onClick)
            .alpha(if (enabled) 1f else .5f)
            .semantics(mergeDescendants = true) { if (playing) stateDescription = playingText }
            .padding(horizontal = 4.dp, vertical = 8.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterVertically),
    ) {
        if (busy) CircularProgressIndicator(Modifier.size(30.dp), color = c.pet.petDeep, strokeWidth = 3.dp)
        else Icon(F1d0Icons.scene(scene), null, Modifier.size(34.dp), tint = if (playing) Color.White else c.pet.petDeep)
        Text(
            stringResource(scene.labelRes()), style = MaterialTheme.typography.labelMedium.copy(fontSize = 13.sp, lineHeight = 15.sp),
            color = fg, textAlign = TextAlign.Center,
        )
    }
}

@Preview(widthDp = 390, heightDp = 1100, showBackground = true, backgroundColor = 0xFFFFF1F6)
@Composable
private fun ScenesPreview() {
    F1d0Theme(petColor = FakeData.LUNA_COLOR) {
        Column(Modifier.padding(20.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            ScenesBody("Luna", PetSex.FEMALE, Scene.READ, emptySet(), true, {}, {})
        }
    }
}
