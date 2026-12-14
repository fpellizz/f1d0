package io.github.fpellizz.f1d0.ui.settings

import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.dp
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.ui.common.presetColorName
import io.github.fpellizz.f1d0.ui.components.F1d0TextField
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.theme.F1d0Palette
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme

private val RING = Color(0x2434214A)
private val CONIC = Brush.sweepGradient(
    listOf(Color(0xFFFF5A5F), Color(0xFFFFD23F), Color(0xFF3DE0A0), Color(0xFF4F8CFF), Color(0xFFB15CFF), Color(0xFFFF5A5F)),
)

private fun rgbColor(rgb: Int) = Color(0xFF000000.toInt() or (rgb and 0xFFFFFF))

/** 10 round swatches + a custom one (conic gradient) that opens [CustomColorDialog]. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun ColorPicker(selected: Int, enabled: Boolean, onPick: (Int) -> Unit, modifier: Modifier = Modifier) {
    var dialog by remember { mutableStateOf(false) }
    val presets = F1d0Palette.PetPresets
    val isCustom = presets.none { it == (selected and 0xFFFFFF) }
    FlowRow(modifier, horizontalArrangement = Arrangement.spacedBy(2.dp), verticalArrangement = Arrangement.spacedBy(2.dp)) {
        presets.forEach { rgb ->
            Swatch(
                fill = SolidFill(rgbColor(rgb)), selected = !isCustom && rgb == (selected and 0xFFFFFF), enabled = enabled,
                description = stringResource(presetColorName(rgb)), onClick = { onPick(rgb) },
            )
        }
        Swatch(
            fill = null, selected = isCustom, enabled = enabled,
            description = stringResource(R.string.color_custom), onClick = { dialog = true },
        )
    }
    if (dialog) {
        CustomColorDialog(initial = selected, onDismiss = { dialog = false }, onApply = { dialog = false; onPick(it) })
    }
}

private class SolidFill(val color: Color)

@Composable
private fun Swatch(fill: SolidFill?, selected: Boolean, enabled: Boolean, description: String, onClick: () -> Unit) {
    val ink = F1d0Theme.colors.ink
    Box(
        Modifier
            .size(54.dp)
            .alpha(if (enabled) 1f else .5f)
            .drawBehind {
                if (selected) drawCircle(ink, radius = (24 + 3 + 1.5f).dp.toPx(), center = Offset(size.width / 2, size.height / 2), style = Stroke(3.dp.toPx()))
            }
            .selectable(selected = selected, enabled = enabled, role = Role.RadioButton, onClick = onClick)
            .semantics { contentDescription = description },
        contentAlignment = Alignment.Center,
    ) {
        Box(
            Modifier.size(48.dp).clip(CircleShape)
                .then(if (fill != null) Modifier.background(fill.color) else Modifier.background(CONIC))
                .border(2.dp, RING, CircleShape),
        )
    }
}

/** Hue / saturation / value sliders and a hex field; the board lightens colours that are too dark. */
@Composable
fun CustomColorDialog(initial: Int, onDismiss: () -> Unit, onApply: (Int) -> Unit) {
    val hsv = remember {
        FloatArray(3).also { android.graphics.Color.colorToHSV(0xFF000000.toInt() or (initial and 0xFFFFFF), it) }
    }
    var h by remember { mutableFloatStateOf(hsv[0]) }
    var s by remember { mutableFloatStateOf(hsv[1]) }
    var v by remember { mutableFloatStateOf(hsv[2]) }
    fun rgb(): Int = android.graphics.Color.HSVToColor(floatArrayOf(h, s, v)) and 0xFFFFFF
    var hex by remember { mutableStateOf("%06X".format(initial and 0xFFFFFF)) }
    val c = F1d0Theme.colors
    val sliderColors = SliderDefaults.colors(thumbColor = c.pet.petDeep, activeTrackColor = c.pet.petDeep, inactiveTrackColor = c.pet.petSoft)

    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = c.surface,
        title = { Text(stringResource(R.string.set_color_dialog_title), style = MaterialTheme.typography.titleMedium, color = c.ink) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                val preview = stringResource(R.string.set_color_preview)
                Box(
                    Modifier.size(56.dp).clip(CircleShape).background(rgbColor(brightenRgb(rgb()))).border(2.dp, RING, CircleShape)
                        .semantics { contentDescription = preview }.align(Alignment.CenterHorizontally),
                )
                @Composable
                fun channel(label: String, value: Float, range: ClosedFloatingPointRange<Float>, set: (Float) -> Unit) {
                    Text(label, style = MaterialTheme.typography.labelMedium, color = c.ink2)
                    Slider(
                        value = value, onValueChange = { set(it); hex = "%06X".format(rgb()) }, valueRange = range, colors = sliderColors,
                        modifier = Modifier.semantics { contentDescription = label },
                    )
                }
                channel(stringResource(R.string.set_color_hue), h, 0f..360f) { h = it }
                channel(stringResource(R.string.set_color_sat), s, 0f..1f) { s = it }
                channel(stringResource(R.string.set_color_val), v, 0f..1f) { v = it }
                F1d0TextField(
                    label = stringResource(R.string.set_color_hex), value = hex, modifier = Modifier.padding(top = 4.dp),
                    onValueChange = { t ->
                        val clean = t.removePrefix("#").filter { it.isLetterOrDigit() }.take(6).uppercase()
                        hex = clean
                        if (clean.length == 6 && clean.all { it in "0123456789ABCDEF" }) {
                            val col = clean.toInt(16)
                            val tmp = FloatArray(3)
                            android.graphics.Color.colorToHSV(0xFF000000.toInt() or col, tmp)
                            h = tmp[0]; s = tmp[1]; v = tmp[2]
                        }
                    },
                )
                Note(stringResource(R.string.set_color_dark_note))
            }
        },
        confirmButton = { PillButton(stringResource(R.string.action_ok), { onApply(rgb()) }, style = PillStyle.PRIMARY) },
        dismissButton = { PillButton(stringResource(R.string.action_cancel), onDismiss, style = PillStyle.GHOST) },
    )
}
