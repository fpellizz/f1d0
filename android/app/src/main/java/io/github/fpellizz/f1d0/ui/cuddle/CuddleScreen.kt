package io.github.fpellizz.f1d0.ui.cuddle

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.LinearOutSlowInEasing
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.ripple
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.scale
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.fake.FakeData
import io.github.fpellizz.f1d0.core.model.Friend
import io.github.fpellizz.f1d0.core.model.FriendSide
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.PetStatus
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.artMood
import io.github.fpellizz.f1d0.ui.common.portraitDescription
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.Illustrations
import io.github.fpellizz.f1d0.ui.components.PetPortrait
import io.github.fpellizz.f1d0.ui.components.rememberReducedMotion
import io.github.fpellizz.f1d0.ui.components.rememberSquishState
import io.github.fpellizz.f1d0.ui.components.squish
import io.github.fpellizz.f1d0.ui.theme.F1d0Shapes
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/**
 * Gioca e coccole (ux.md §3.3, mockup `#play`): small portrait with a speech bubble, the huge pink
 * "Accarezza" cushion (hearts float up), and six tiles: play, surprise, ball to a friend,
 * card / time / QR on the display.
 */
@Composable
fun CuddleScreen(onBack: () -> Unit, vm: CuddleViewModel = hiltViewModel()) {
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val bubble by vm.bubble.collectAsStateWithLifecycle()
    val friend by vm.ballFriend.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val petted by vm.petted.collectAsStateWithLifecycle()
    val bounced by vm.bounced.collectAsStateWithLifecycle()
    val refreshing by vm.refreshing.collectAsStateWithLifecycle()
    val status = state?.status
    val offline = state?.reachability == Reachability.UNREACHABLE
    val name = status?.config?.name ?: pet?.name.orEmpty()

    F1d0Screen(
        title = stringResource(R.string.title_cuddle), onBack = onBack, messages = vm.messages,
        refreshing = refreshing, onRefresh = vm::refresh,
        banner = if (offline) {
            { Banner(stringResource(R.string.err_unreachable, name), actionLabel = stringResource(R.string.action_retry), onAction = vm::refresh) }
        } else null,
    ) {
        CuddleBody(
            name = name, status = status, petAnimal = pet?.animal, bubble = bubble, friend = friend, busy = busy,
            petted = petted, bounced = bounced, enabled = !offline,
            onCaress = vm::caress, onPlay = vm::play, onSurprise = vm::surprise, onBall = vm::ball,
            onStats = vm::stats, onClock = vm::clock, onQr = vm::qr,
        )
    }
}

@Composable
private fun CuddleBody(
    name: String,
    status: PetStatus?,
    petAnimal: io.github.fpellizz.f1d0.core.model.Animal?,
    bubble: Bubble,
    friend: Friend?,
    busy: Set<String>,
    petted: Int,
    bounced: Int,
    enabled: Boolean,
    onCaress: () -> Unit,
    onPlay: () -> Unit,
    onSurprise: () -> Unit,
    onBall: () -> Unit,
    onStats: () -> Unit,
    onClock: () -> Unit,
    onQr: () -> Unit,
) {
    val c = F1d0Theme.colors
    val squish = rememberSquishState()
    LaunchedEffect(bounced) { if (bounced > 0) squish.play() }
    val animal = status?.config?.animal ?: petAnimal
    val sex = status?.config?.sex ?: PetSex.UNSET

    // ---- stage: portrait + speech bubble ----
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(14.dp)) {
        if (animal != null) {
            PetPortrait(
                animal, status?.artMood() ?: Mood.IDLE, Modifier.size(120.dp).squish(squish),
                contentDescription = portraitDescription(name, animal, sex, status?.mood ?: Mood.IDLE),
            )
        }
        val text = when {
            status?.asleep == true && bubble == Bubble.IDLE -> stringResource(R.string.cuddle_bubble_asleep)
            else -> stringResource(
                when (bubble) {
                    Bubble.IDLE -> R.string.cuddle_bubble_idle
                    Bubble.PETTED -> R.string.cuddle_bubble_petted
                    Bubble.PLAY -> R.string.cuddle_bubble_play
                    Bubble.SURPRISE -> R.string.cuddle_bubble_surprise
                    Bubble.BALL -> R.string.cuddle_bubble_ball
                    Bubble.DISPLAY -> R.string.cuddle_bubble_display
                },
            )
        }
        Text(
            text,
            style = MaterialTheme.typography.titleSmall.copy(fontSize = 15.sp, lineHeight = 20.sp),
            color = c.ink,
            modifier = Modifier.weight(1f).clip(F1d0Shapes.Bubble).background(c.surface).padding(horizontal = 14.dp, vertical = 12.dp)
                .semantics { liveRegion = LiveRegionMode.Polite },
        )
    }

    // ---- Accarezza ----
    PetButton(enabled = enabled, busy = "pet" in busy, petted = petted, onClick = onCaress)

    // ---- tiles ----
    val twoCols = LocalConfiguration.current.fontScale < 1.6f
    val ballSub = when {
        friend == null -> stringResource(R.string.cuddle_ball_nobody)
        friend.side == FriendSide.LEFT -> stringResource(R.string.cuddle_ball_left)
        friend.side == FriendSide.RIGHT -> stringResource(R.string.cuddle_ball_right)
        else -> stringResource(R.string.cuddle_ball_near)
    }
    val tiles = listOf(
        TileSpec(F1d0Icons.Ball, stringResource(R.string.cuddle_play), stringResource(R.string.cuddle_play_sub), "play", enabled, onPlay),
        TileSpec(F1d0Icons.Dice, stringResource(R.string.cuddle_surprise), stringResource(R.string.cuddle_surprise_sub), "random", enabled, onSurprise),
        TileSpec(
            F1d0Icons.Pass,
            friend?.let { stringResource(R.string.cuddle_ball, it.name) } ?: stringResource(R.string.cuddle_ball_generic),
            ballSub, "ball", enabled && friend != null, onBall,
        ),
        TileSpec(F1d0Icons.Card, stringResource(R.string.cuddle_stats), stringResource(R.string.cuddle_stats_sub), "stats", enabled, onStats),
        TileSpec(F1d0Icons.Clock, stringResource(R.string.cuddle_clock), stringResource(R.string.cuddle_clock_sub), "clock", enabled, onClock),
        TileSpec(F1d0Icons.Qr, stringResource(R.string.cuddle_qr), stringResource(R.string.cuddle_qr_sub), "qr", enabled, onQr),
    )
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        tiles.chunked(if (twoCols) 2 else 1).forEach { row ->
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                row.forEach { t -> Tile(t, t.key in busy, Modifier.weight(1f)) }
            }
        }
    }
}

private data class TileSpec(val icon: ImageVector, val title: String, val sub: String, val key: String, val enabled: Boolean, val onClick: () -> Unit)

/** `.tile`: white, radius 26, min 104 dp, icon 36 dp top-left, title + sub bottom; press scale .96. */
@Composable
private fun Tile(t: TileSpec, busy: Boolean, modifier: Modifier) {
    val c = F1d0Theme.colors
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Column(
        modifier
            .scale(if (pressed) .96f else 1f)
            .heightIn(min = 104.dp)
            .clip(F1d0Shapes.Card)
            .background(c.surface)
            .clickable(interactionSource = interaction, indication = ripple(), enabled = t.enabled && !busy, role = Role.Button, onClick = t.onClick)
            .alpha(if (t.enabled) 1f else .5f)
            .semantics(mergeDescendants = true) {}
            .padding(14.dp),
        verticalArrangement = Arrangement.SpaceBetween,
    ) {
        Box(Modifier.size(36.dp), contentAlignment = Alignment.Center) {
            if (busy) CircularProgressIndicator(Modifier.size(28.dp), color = c.pet.petDeep, strokeWidth = 3.dp)
            else Icon(t.icon, null, Modifier.size(36.dp), tint = c.pet.petDeep)
        }
        Column(Modifier.padding(top = 10.dp)) {
            Text(t.title, style = MaterialTheme.typography.titleMedium.copy(fontSize = 16.5.sp, lineHeight = 20.sp), color = c.ink)
            Text(t.sub, style = MaterialTheme.typography.bodySmall.copy(fontSize = 12.5.sp), color = c.ink2)
        }
    }
}

/** `.pet-btn`: love-pink cushion, white heart illustration, hearts floating up after each caress. */
@Composable
private fun PetButton(enabled: Boolean, busy: Boolean, petted: Int, onClick: () -> Unit) {
    val c = F1d0Theme.colors
    val reduced = rememberReducedMotion()
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Box(
        Modifier
            .fillMaxWidth()
            .scale(if (pressed) .97f else 1f)
            .heightIn(min = 120.dp)
            .clip(F1d0Shapes.Cushion)
            .background(c.love)
            .clickable(interactionSource = interaction, indication = ripple(color = Color.White), enabled = enabled && !busy, role = Role.Button, onClick = onClick)
            .alpha(if (enabled) 1f else .5f)
            .semantics(mergeDescendants = true) {},
    ) {
        Row(
            Modifier.padding(horizontal = 22.dp, vertical = 18.dp).heightIn(min = 84.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(16.dp),
        ) {
            Image(Illustrations.Pet, null, Modifier.size(64.dp))
            Column {
                Text(stringResource(R.string.cuddle_pet), style = MaterialTheme.typography.headlineMedium.copy(fontSize = 24.sp), color = Color.White)
                Text(stringResource(R.string.cuddle_pet_sub), style = MaterialTheme.typography.bodySmall.copy(fontSize = 13.5.sp, fontWeight = FontWeight(700)), color = Color.White.copy(alpha = .9f))
            }
        }
        if (!reduced) FloatingHearts(petted, Modifier.matchParentSize())
    }
}

/** Six hearts rising 90 dp and fading (`@keyframes float`), staggered by 80 ms. */
@Composable
private fun FloatingHearts(trigger: Int, modifier: Modifier) {
    if (trigger == 0) return
    val anims = remember(trigger) { List(6) { Animatable(0f) } }
    LaunchedEffect(trigger) {
        anims.forEachIndexed { i, a ->
            launch {
                delay(i * 80L)
                a.animateTo(1f, tween(1200, easing = LinearOutSlowInEasing))
            }
        }
    }
    BoxWithConstraints(modifier) {
        val w = maxWidth
        anims.forEachIndexed { i, a ->
            val p = a.value
            if (p > 0f && p < 1f) {
                val alpha = if (p < .2f) p / .2f else 1f - (p - .2f) / .8f
                val scale = .6f + .6f * p
                Icon(
                    F1d0Icons.Heart, null,
                    Modifier
                        .align(Alignment.BottomStart)
                        .offset(x = w * (.20f + i * .12f), y = (-10).dp - 90.dp * p)
                        .size(18.dp)
                        .graphicsLayer { this.alpha = alpha; scaleX = scale; scaleY = scale },
                    tint = Color.White,
                )
            }
        }
    }
}

@Preview(widthDp = 390, heightDp = 860, showBackground = true, backgroundColor = 0xFFFFF1F6)
@Composable
private fun CuddlePreview() {
    F1d0Theme(petColor = FakeData.LUNA_COLOR) {
        Column(Modifier.padding(20.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            CuddleBody(
                "Luna", FakeData.lunaStatus(), null, Bubble.IDLE, FakeData.friendsOf(FakeData.LUNA_ID).first(), emptySet(), 0, 0, true,
                {}, {}, {}, {}, {}, {}, {},
            )
        }
    }
}
