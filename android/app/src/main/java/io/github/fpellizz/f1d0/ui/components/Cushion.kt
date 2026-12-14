package io.github.fpellizz.f1d0.ui.components

import android.provider.Settings
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.keyframes
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.animation.core.EaseInOut
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorMatrix
import androidx.compose.ui.graphics.Paint
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.drawOutline
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.drawIntoCanvas
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.launch

/** Android "Remove animations" (animator duration scale 0): everything static (ux.md §1). */
@Composable
fun rememberReducedMotion(): Boolean {
    val context = LocalContext.current
    if (LocalInspectionMode.current) return false
    return remember {
        Settings.Global.getFloat(context.contentResolver, Settings.Global.ANIMATOR_DURATION_SCALE, 1f) == 0f
    }
}

/** Breathing: up 3 dp and back every 4.5 s, the only spontaneous movement (`.breath`). */
@Composable
fun Modifier.breathing(enabled: Boolean = true): Modifier {
    if (!enabled || rememberReducedMotion()) return this
    val t = rememberInfiniteTransition(label = "breath")
    val p by t.animateFloat(0f, 1f, infiniteRepeatable(tween(2250, easing = EaseInOut), RepeatMode.Reverse), label = "breathP")
    val density = LocalDensity.current
    return graphicsLayer {
        translationY = -with(density) { 3.dp.toPx() } * p
        scaleX = 1f + .01f * p
        scaleY = 1f + .01f * p
    }
}

/** Squish (`@keyframes squish`): call [play] after a tap or an action. */
@Stable
class SquishState(private val reduced: Boolean) {
    val sx = Animatable(1f)
    val sy = Animatable(1f)

    suspend fun play() {
        if (reduced) return
        coroutineScope {
            launch { sx.animateTo(1f, keyframes { durationMillis = 600; 1.08f at 180; .96f at 360; 1f at 600 }) }
            launch { sy.animateTo(1f, keyframes { durationMillis = 600; .92f at 180; 1.05f at 360; 1f at 600 }) }
        }
    }
}

@Composable
fun rememberSquishState(): SquishState {
    val reduced = rememberReducedMotion()
    return remember(reduced) { SquishState(reduced) }
}

fun Modifier.squish(state: SquishState): Modifier = graphicsLayer {
    scaleX = state.sx.value
    scaleY = state.sy.value
}

/** Grey-out of an unreachable pet (`.offline`): desaturated, last known values (ux.md §4). */
fun Modifier.desaturate(enabled: Boolean, amount: Float = .8f): Modifier = if (!enabled) this else drawWithContent {
    val m = ColorMatrix().apply { setToSaturation(1f - amount) }
    val paint = Paint().apply { colorFilter = ColorFilter.colorMatrix(m) }
    drawIntoCanvas { canvas ->
        canvas.saveLayer(androidx.compose.ui.geometry.Rect(0f, 0f, size.width, size.height), paint)
        drawContent()
        canvas.restore()
    }
}

/**
 * The cushion of the portrait (`.hero`): irregular radii, radial gradient white → pet-soft,
 * a flat pet-coloured "shadow" under it, and the dashed stitching 9 dp inside the border.
 */
@Composable
fun CushionHero(
    modifier: Modifier = Modifier,
    contentPadding: Dp = 14.dp,
    content: @Composable ColumnScope.() -> Unit,
) {
    val c = F1d0Theme.colors
    val shape = CUSHION
    val stitch = STITCH
    val density = LocalDensity.current
    Box(modifier.fillMaxWidth().padding(bottom = 8.dp)) {
        Column(
            Modifier
                .fillMaxWidth()
                .drawBehind {
                    // box-shadow: 0 10px 0 -2px pet/22%
                    val sh = shape.createOutline(Size(size.width - 4.dp.toPx(), size.height), layoutDirection, this)
                    translate(2.dp.toPx(), 8.dp.toPx()) { drawOutline(sh, c.pet.pet.copy(alpha = .22f)) }
                    val o = shape.createOutline(size, layoutDirection, this)
                    drawOutline(
                        o,
                        Brush.radialGradient(
                            0f to Color.White, .7f to c.pet.petSoft,
                            center = androidx.compose.ui.geometry.Offset(size.width / 2, size.height * .2f),
                            radius = size.width * .75f,
                        ),
                    )
                    val inset = with(density) { 9.dp.toPx() }
                    val inner = stitch.createOutline(Size(size.width - 2 * inset, size.height - 2 * inset), layoutDirection, this)
                    translate(inset, inset) {
                        drawOutline(
                            inner, c.pet.pet.copy(alpha = .38f),
                            style = Stroke(width = 2.5.dp.toPx(), pathEffect = PathEffect.dashPathEffect(floatArrayOf(7.dp.toPx(), 5.dp.toPx()))),
                        )
                    }
                }
                .padding(horizontal = 16.dp, vertical = contentPadding),
            horizontalAlignment = Alignment.CenterHorizontally,
            content = content,
        )
    }
}

private val CUSHION = RoundedCornerShape(topStart = 46.dp, topEnd = 48.dp, bottomEnd = 52.dp, bottomStart = 50.dp)
private val STITCH = RoundedCornerShape(topStart = 38.dp, topEnd = 40.dp, bottomEnd = 44.dp, bottomStart = 42.dp)

/** Circle avatar of a pet with a coloured ring (`.pet-row .av`). */
@Composable
fun PetAvatar(content: @Composable BoxScope.() -> Unit, ring: Color?, modifier: Modifier = Modifier, background: Color = Color.White) {
    Box(
        modifier
            .drawBehind {
                if (ring != null) drawCircle(ring, radius = size.minDimension / 2 + 3.dp.toPx())
                drawCircle(background)
            }
            .padding(2.dp),
        contentAlignment = Alignment.Center,
        content = content,
    )
}
