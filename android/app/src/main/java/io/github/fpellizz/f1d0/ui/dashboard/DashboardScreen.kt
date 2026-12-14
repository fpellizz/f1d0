package io.github.fpellizz.f1d0.ui.dashboard

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.scale
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.model.DiaryEntry
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.PetState
import io.github.fpellizz.f1d0.core.model.PetStatus
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.core.model.Scene
import io.github.fpellizz.f1d0.core.fake.FakeData
import io.github.fpellizz.f1d0.ui.common.Format
import io.github.fpellizz.f1d0.ui.common.UiText
import io.github.fpellizz.f1d0.ui.common.artMood
import io.github.fpellizz.f1d0.ui.common.labelRes
import io.github.fpellizz.f1d0.ui.common.moodChipText
import io.github.fpellizz.f1d0.ui.common.portraitDescription
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.CushionHero
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.Illustrations
import io.github.fpellizz.f1d0.ui.components.KebabItem
import io.github.fpellizz.f1d0.ui.components.NeedRow
import io.github.fpellizz.f1d0.ui.components.PetPortrait
import io.github.fpellizz.f1d0.ui.components.StatusChip
import io.github.fpellizz.f1d0.ui.components.breathing
import io.github.fpellizz.f1d0.ui.components.desaturate
import io.github.fpellizz.f1d0.ui.components.rememberSquishState
import io.github.fpellizz.f1d0.ui.components.squish
import io.github.fpellizz.f1d0.ui.theme.F1d0Shapes
import io.github.fpellizz.f1d0.ui.theme.F1d0TextStyles
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.emptyFlow
import kotlinx.coroutines.launch

/**
 * Dashboard (ux.md §3.2, mockup `#dash`): pet switcher + kebab, portrait on the stitched cushion
 * (tap = caress), name, age, mood and presence chips, jelly need bars, last diary line, the three
 * big cushion buttons. Offline: yellow banner, last values desaturated, actions disabled.
 */
@Composable
fun DashboardScreen(
    onCuddle: () -> Unit,
    onMoods: () -> Unit,
    onScenes: () -> Unit,
    onMemories: () -> Unit,
    onMenu: (KebabItem) -> Unit,
    onAddPet: () -> Unit,
    vm: DashboardViewModel = hiltViewModel(),
) {
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val entries by vm.entries.collectAsStateWithLifecycle()
    val diary by vm.lastDiary.collectAsStateWithLifecycle()
    val refreshing by vm.refreshing.collectAsStateWithLifecycle()
    val caressed by vm.caressed.collectAsStateWithLifecycle()
    var sheet by remember { mutableStateOf(false) }

    DashboardContent(
        pet = pet, state = state, lastDiary = diary, refreshing = refreshing, caressed = caressed, messages = vm.messages,
        onRefresh = vm::refresh, onCaress = vm::caress, onSwitcher = { sheet = true },
        onCuddle = onCuddle, onMoods = onMoods, onScenes = onScenes, onMemories = onMemories, onMenu = onMenu,
    )
    if (sheet) {
        PetSwitcherSheet(
            entries = entries, selected = pet?.id,
            onPick = { e -> sheet = false; vm.select(e.pet.id); vm.message(UiText.of(R.string.sheet_picked, e.state?.status?.config?.name ?: e.pet.name)) },
            onAdd = { sheet = false; onAddPet() },
            onDismiss = { sheet = false },
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun DashboardContent(
    pet: PairedPet?,
    state: PetState?,
    lastDiary: DiaryEntry?,
    refreshing: Boolean,
    caressed: Int,
    messages: Flow<UiText>,
    onRefresh: () -> Unit,
    onCaress: () -> Unit,
    onSwitcher: () -> Unit,
    onCuddle: () -> Unit,
    onMoods: () -> Unit,
    onScenes: () -> Unit,
    onMemories: () -> Unit,
    onMenu: (KebabItem) -> Unit,
) {
    val c = F1d0Theme.colors
    val ctx = LocalContext.current
    val status: PetStatus? = state?.status
    val name = status?.config?.name ?: pet?.name.orEmpty()
    val animal = status?.config?.animal ?: pet?.animal
    val sex = status?.config?.sex ?: PetSex.UNSET
    val offline = state?.reachability == Reachability.UNREACHABLE
    val squish = rememberSquishState()
    val scope = rememberCoroutineScope()
    LaunchedEffect(caressed) { if (caressed > 0) squish.play() }

    F1d0Screen(
        title = null,
        messages = messages,
        refreshing = refreshing,
        onRefresh = onRefresh,
        contentPadding = false,
        leading = {
            Switcher(pet = pet, name = name, onClick = onSwitcher)
        },
        onMenu = onMenu,
        banner = if (offline) {
            {
                val since = state?.lastContactMillis?.let { (System.currentTimeMillis() - it) / 1000 }
                val text = if (since != null && since >= 60) {
                    stringResource(if (sex == PetSex.FEMALE) R.string.offline_banner_f else R.string.offline_banner_m, name, Format.duration(ctx, since))
                } else {
                    stringResource(if (sex == PetSex.FEMALE) R.string.offline_banner_now_f else R.string.offline_banner_now_m, name)
                }
                Banner(text, Modifier.padding(horizontal = 20.dp), actionLabel = stringResource(R.string.action_retry), onAction = onRefresh)
            }
        } else null,
    ) {
        // ---- hero: portrait on the cushion ----
        CushionHero(Modifier.padding(horizontal = 20.dp, vertical = 2.dp)) {
            if (animal != null) {
                val mood = status?.artMood() ?: Mood.IDLE
                val desc = portraitDescription(name, animal, sex, status?.mood ?: Mood.IDLE)
                val petAction = stringResource(R.string.dash_pet_action)
                Box(
                    Modifier
                        .size(172.dp)
                        .clip(CircleShape)
                        .clickable(enabled = !offline, role = Role.Button, onClickLabel = petAction) {
                            scope.launch { squish.play() }
                            onCaress()
                        }
                        .semantics { contentDescription = desc },
                ) {
                    PetPortrait(
                        animal, mood,
                        Modifier.size(172.dp).breathing(!offline).squish(squish).desaturate(offline, .6f),
                    )
                }
            }
            Text(name, style = F1d0TextStyles.PetName, color = c.ink, textAlign = TextAlign.Center, modifier = Modifier.padding(top = 0.dp))
            if (status != null && animal != null) {
                Text(
                    stringResource(
                        R.string.dash_sub,
                        stringResource(animal.labelRes(sex)),
                        stringResource(status.life.stage.labelRes(sex)),
                        Format.days(ctx, status.life.ageDays),
                    ),
                    style = MaterialTheme.typography.bodyLarge.copy(fontSize = 15.sp),
                    color = c.ink2, textAlign = TextAlign.Center, modifier = Modifier.padding(top = 4.dp),
                )
            }
            FlowRow(
                Modifier.fillMaxWidth().padding(top = 10.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterHorizontally),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                if (status != null) {
                    val moodText = moodChipText(status)
                    val moodA11y = stringResource(R.string.dash_mood_a11y, moodText)
                    StatusChip(moodText, icon = F1d0Icons.Face, modifier = Modifier.semantics { contentDescription = moodA11y })
                }
                val (presence, on) = presenceText(state)
                StatusChip(presence, dot = if (on) c.energy else Color(0xFFB7A9C4))
            }
        }

        // ---- needs, diary, buttons (greyed when offline) ----
        Column(
            Modifier.padding(horizontal = 20.dp).desaturate(offline).alpha(if (offline) .55f else 1f),
            verticalArrangement = Arrangement.spacedBy(18.dp),
        ) {
            status?.needs?.let { n ->
                Column(Modifier.padding(top = 2.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    NeedRow(F1d0Icons.Bolt, stringResource(R.string.need_energy), n.energy, c.energy, c.energy, c.energySoft, stringResource(R.string.need_a11y, stringResource(R.string.need_energy), n.energy))
                    NeedRow(F1d0Icons.Heart, stringResource(R.string.need_affection), n.affection, c.love, c.love, c.loveSoft, stringResource(R.string.need_a11y, stringResource(R.string.need_affection), n.affection))
                    NeedRow(F1d0Icons.Ball, stringResource(R.string.need_fun_short), n.play, c.fun_, c.funBright, c.funSoft, stringResource(R.string.need_a11y, stringResource(R.string.need_fun), n.play))
                }
            }

            DiaryPeek(lastDiary, enabled = !offline, onClick = onMemories)

            BigCushionButton(
                title = stringResource(R.string.title_cuddle), sub = stringResource(R.string.dash_play_sub), art = Illustrations.Play,
                bg = c.pet.petDeep, fg = Color.White, wide = true, enabled = !offline, onClick = onCuddle, modifier = Modifier.fillMaxWidth(),
            )
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                BigCushionButton(
                    title = stringResource(R.string.title_moods), sub = stringResource(R.string.dash_moods_sub), art = Illustrations.Mood,
                    bg = Color(0xFFFFE3EC), fg = Color(0xFF8E1F45), enabled = !offline, onClick = onMoods, modifier = Modifier.weight(1f),
                )
                BigCushionButton(
                    title = stringResource(R.string.title_scenes), sub = stringResource(R.string.dash_scenes_sub, Scene.entries.size), art = Illustrations.Anim,
                    bg = Color(0xFFDDF3FF), fg = Color(0xFF0F5676), enabled = !offline, onClick = onScenes, modifier = Modifier.weight(1f),
                )
            }
        }
    }
}

/** `.switcher`: mini portrait + name + chevron, white pill with a flat line shadow. */
@Composable
private fun Switcher(pet: PairedPet?, name: String, onClick: () -> Unit) {
    val c = F1d0Theme.colors
    val a11y = stringResource(R.string.dash_switcher_a11y, name)
    Row(
        Modifier
            .height(48.dp)
            .drawBehind {
                val r = 24.dp.toPx()
                drawRoundRect(c.line, topLeft = Offset(0f, 2.dp.toPx()), size = size, cornerRadius = androidx.compose.ui.geometry.CornerRadius(r))
            }
            .clip(RoundedCornerShape(24.dp))
            .background(c.surface)
            .clickable(role = Role.Button, onClick = onClick)
            .semantics(mergeDescendants = true) { contentDescription = a11y }
            .padding(start = 6.dp, end = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Box(Modifier.size(36.dp).clip(CircleShape).background(c.pet.petSoft)) {
            if (pet != null) PetPortrait(pet.animal, Mood.IDLE, Modifier.size(36.dp))
        }
        Text(name, style = MaterialTheme.typography.titleMedium, color = c.ink, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(end = 0.dp))
        Icon(F1d0Icons.ChevronDown, null, Modifier.size(18.dp), tint = c.ink)
    }
}

@Composable
private fun presenceText(state: PetState?): Pair<String, Boolean> {
    val s = state?.status
    return when {
        state == null || state.reachability == Reachability.UNKNOWN && s == null -> stringResource(R.string.dash_presence_unknown) to false
        state.reachability == Reachability.UNREACHABLE -> stringResource(R.string.dash_presence_unreachable) to false
        s == null -> stringResource(R.string.dash_presence_unknown) to false
        s.presence.ble.near && s.presence.wifiPhone.near -> stringResource(R.string.dash_presence_both) to true
        s.presence.wifiPhone.near -> stringResource(R.string.dash_presence_wifi) to true
        s.presence.ble.near -> stringResource(R.string.dash_presence_bt) to true
        else -> stringResource(R.string.dash_presence_away) to false
    }
}

/** `.diary-peek`: last diary line with its time, opens Memories. */
@Composable
private fun DiaryPeek(entry: DiaryEntry?, enabled: Boolean, onClick: () -> Unit) {
    val c = F1d0Theme.colors
    val ctx = LocalContext.current
    Row(
        Modifier
            .fillMaxWidth()
            .heightIn(min = 56.dp)
            .clip(RoundedCornerShape(20.dp))
            .background(c.surface)
            .clickable(enabled = enabled, role = Role.Button, onClickLabel = stringResource(R.string.dash_diary_open), onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Column(Modifier.weight(1f)) {
            if (entry != null) {
                Text(
                    stringResource(R.string.dash_diary_from, Format.diaryTime(ctx, entry.epochSeconds)),
                    style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.5.sp), color = c.ink2,
                )
                Text(UiText.Firmware(entry.text).resolve(ctx), style = MaterialTheme.typography.bodyMedium, color = c.ink, maxLines = 2, overflow = TextOverflow.Ellipsis)
            } else {
                Text(stringResource(R.string.dash_diary_empty), style = MaterialTheme.typography.bodyMedium, color = c.ink2)
            }
        }
        Icon(F1d0Icons.Book, null, Modifier.size(22.dp), tint = c.pet.petDeep)
    }
}

/** `.cushion` big buttons: irregular radii, illustration + 18 sp / 900 title + small sub, press scale .96. */
@Composable
private fun BigCushionButton(
    title: String,
    sub: String,
    art: ImageVector,
    bg: Color,
    fg: Color,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    wide: Boolean = false,
    enabled: Boolean = true,
) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val scale = if (pressed) .96f else 1f
    val content: @Composable () -> Unit = {
        Column {
            Text(title, style = MaterialTheme.typography.titleMedium.copy(fontSize = 18.sp, lineHeight = 21.sp), color = fg)
            Text(sub, style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.5.sp, fontWeight = FontWeight(700)), color = fg.copy(alpha = .8f), modifier = Modifier.padding(top = 2.dp))
        }
    }
    Box(
        modifier
            .scale(scale)
            .heightIn(min = if (wide) 96.dp else 112.dp)
            .clip(F1d0Shapes.CushionButton)
            .background(bg)
            .clickable(interactionSource = interaction, indication = androidx.compose.material3.ripple(), enabled = enabled, role = Role.Button, onClick = onClick)
            .semantics(mergeDescendants = true) {}
            .padding(16.dp),
    ) {
        if (wide) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(16.dp), modifier = Modifier.heightIn(min = 64.dp)) {
                Image(art, null, Modifier.size(56.dp))
                content()
            }
        } else {
            Column(Modifier.heightIn(min = 80.dp), verticalArrangement = Arrangement.SpaceBetween) {
                Image(art, null, Modifier.size(40.dp))
                content()
            }
        }
    }
}

@Preview(widthDp = 390, heightDp = 900, showBackground = true, backgroundColor = 0xFFFFF1F6)
@Composable
private fun DashboardPreview() {
    val st = PetState(FakeData.LUNA_ID, FakeData.lunaStatus(), Reachability.REACHABLE, 0L)
    F1d0Theme(petColor = FakeData.LUNA_COLOR) {
        DashboardContent(
            FakeData.luna, st, FakeData.lunaDiary.first(), false, 0, emptyFlow(),
            {}, {}, {}, {}, {}, {}, {}, {},
        )
    }
}

@Preview(widthDp = 390, heightDp = 900, showBackground = true, backgroundColor = 0xFFFFF1F6)
@Composable
private fun DashboardOfflinePreview() {
    val st = PetState(FakeData.FIGARO_ID, FakeData.figaroStatus(), Reachability.UNREACHABLE, System.currentTimeMillis() - 7_200_000)
    F1d0Theme(petColor = FakeData.FIGARO_COLOR) {
        DashboardContent(FakeData.figaro, st, null, false, 0, emptyFlow(), {}, {}, {}, {}, {}, {}, {}, {})
    }
}
