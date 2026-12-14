package io.github.fpellizz.f1d0.ui.components

import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.semantics.ProgressBarRangeInfo
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.fpellizz.f1d0.ui.theme.F1d0Shapes
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme

/*
 * Building blocks of the "cushion" design (docs/app/mockup/index.html): cards, lists, pill
 * buttons, switches, segmented control, jelly need bars, chips, banners. Regular radii = settings,
 * irregular radii (CushionHero, cushion buttons) = things that belong to the pet (ux.md §1).
 */

// ---------------------------------------------------------------- buttons

enum class PillStyle { PRIMARY, SOFT, DANGER, GHOST }

/** `.btn`: pill, min 48 dp, weight 900. PRIMARY = pet-deep, SOFT = pet-soft, DANGER, GHOST (transparent). */
@Composable
fun PillButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    style: PillStyle = PillStyle.SOFT,
    icon: ImageVector? = null,
    enabled: Boolean = true,
    busy: Boolean = false,
    minHeight: Dp = 48.dp,
) {
    val c = F1d0Theme.colors
    val (bg, fg) = when (style) {
        PillStyle.PRIMARY -> c.pet.petDeep to c.pet.onPetDeep
        PillStyle.SOFT -> c.pet.petSoft to c.pet.petDeep
        PillStyle.DANGER -> Color(0xFFFFE4E8) to c.danger
        PillStyle.GHOST -> Color.Transparent to c.pet.petDeep
    }
    Surface(
        onClick = onClick,
        enabled = enabled && !busy,
        shape = F1d0Shapes.Button,
        color = bg,
        contentColor = fg,
        modifier = modifier.heightIn(min = minHeight).alpha(if (enabled) 1f else .5f),
    ) {
        Row(
            Modifier.padding(horizontal = 20.dp, vertical = 8.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterHorizontally),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            if (busy) {
                CircularProgressIndicator(Modifier.size(18.dp), color = fg, strokeWidth = 2.5.dp)
            } else if (icon != null) {
                Icon(icon, null, Modifier.size(20.dp))
            }
            Text(text, style = MaterialTheme.typography.labelLarge, textAlign = TextAlign.Center)
        }
    }
}

/** Round 48 dp icon button tinted ink (top bars, small actions). */
@Composable
fun RoundIconButton(icon: ImageVector, contentDescription: String?, onClick: () -> Unit, modifier: Modifier = Modifier, tint: Color = F1d0Theme.colors.ink, enabled: Boolean = true) {
    Box(
        modifier
            .size(48.dp)
            .clip(CircleShape)
            .clickable(enabled = enabled, role = Role.Button, onClick = onClick)
            .semantics { if (contentDescription != null) this.contentDescription = contentDescription },
        contentAlignment = Alignment.Center,
    ) {
        Icon(icon, null, Modifier.size(24.dp).alpha(if (enabled) 1f else .4f), tint = tint)
    }
}

// ---------------------------------------------------------------- cards and text

/** `.card`: white, radius 26, padding 18; optional title row with a pet-deep icon. */
@Composable
fun SectionCard(
    modifier: Modifier = Modifier,
    title: String? = null,
    icon: ImageVector? = null,
    trailing: (@Composable RowScope.() -> Unit)? = null,
    content: @Composable ColumnScope.() -> Unit,
) {
    Column(
        modifier.fillMaxWidth().clip(F1d0Shapes.Card).background(F1d0Theme.colors.surface).padding(18.dp),
    ) {
        if (title != null) {
            Row(Modifier.padding(bottom = 10.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                if (icon != null) Icon(icon, null, Modifier.size(20.dp), tint = F1d0Theme.colors.pet.petDeep)
                Text(title, style = MaterialTheme.typography.titleMedium, color = F1d0Theme.colors.ink, modifier = Modifier.weight(1f).semantics { heading() })
                trailing?.invoke(this)
            }
        }
        content()
    }
}

/** `.lead`: intro paragraph under the top bar. */
@Composable
fun Lead(text: String, modifier: Modifier = Modifier) {
    Text(text, style = MaterialTheme.typography.bodyLarge.copy(fontSize = 15.sp, lineHeight = 22.sp), color = F1d0Theme.colors.ink2, modifier = modifier.padding(start = 4.dp, end = 4.dp, top = 2.dp, bottom = 4.dp))
}

/** `.note`: small secondary text in cards. */
@Composable
fun Note(text: String, modifier: Modifier = Modifier, color: Color = F1d0Theme.colors.ink2) {
    Text(text, style = MaterialTheme.typography.bodySmall.copy(fontSize = 13.5.sp, lineHeight = 19.sp, fontWeight = FontWeight(600)), color = color, modifier = modifier.padding(top = 8.dp))
}

/** `.group-t`: small group heading. */
@Composable
fun GroupTitle(text: String, modifier: Modifier = Modifier) {
    Text(text, style = MaterialTheme.typography.titleSmall, color = F1d0Theme.colors.ink2, modifier = modifier.padding(start = 4.dp, top = 10.dp, bottom = 0.dp).semantics { heading() })
}

/** `.kv`: key/value table (Info). */
@Composable
fun KeyValues(rows: List<Pair<String, String>>, modifier: Modifier = Modifier, highlight: Set<Int> = emptySet()) {
    Column(modifier, verticalArrangement = Arrangement.spacedBy(8.dp)) {
        rows.forEachIndexed { i, (k, v) ->
            Row(Modifier.fillMaxWidth().semantics(mergeDescendants = true) {}, horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                Text(k, style = MaterialTheme.typography.bodyMedium, color = F1d0Theme.colors.ink2)
                Text(
                    v, style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight(800)),
                    color = if (i in highlight) F1d0Theme.colors.pet.petDeep else F1d0Theme.colors.ink,
                    textAlign = TextAlign.End, modifier = Modifier.weight(1f),
                )
            }
        }
    }
}

// ---------------------------------------------------------------- lists

/** `.list`: white rounded group of rows. Rows draw their own top divider (pass `divider = false` to the first). */
@Composable
fun ListGroup(modifier: Modifier = Modifier, background: Color = F1d0Theme.colors.surface, content: @Composable ColumnScope.() -> Unit) {
    Column(modifier.fillMaxWidth().clip(F1d0Shapes.Card).background(background), content = content)
}

/**
 * `.li`: 64 dp row with a leading icon (or custom [leading]), title + subtitle, and a trailing
 * slot (switch, chevron…). Clickable when [onClick] is set.
 */
@Composable
fun ListRow(
    title: String,
    modifier: Modifier = Modifier,
    subtitle: String? = null,
    icon: ImageVector? = null,
    leading: (@Composable () -> Unit)? = null,
    divider: Boolean = true,
    chevron: Boolean = false,
    enabled: Boolean = true,
    onClick: (() -> Unit)? = null,
    trailing: (@Composable RowScope.() -> Unit)? = null,
    below: (@Composable ColumnScope.() -> Unit)? = null,
) {
    val c = F1d0Theme.colors
    Column(
        modifier
            .fillMaxWidth()
            .then(if (divider) Modifier.drawBehind { drawLine(c.line, Offset(0f, 0f), Offset(size.width, 0f), 1.5.dp.toPx()) } else Modifier)
            .then(if (onClick != null) Modifier.clickable(enabled = enabled, role = Role.Button, onClick = onClick) else Modifier)
            .alpha(if (enabled) 1f else .5f)
            .heightIn(min = 64.dp)
            .padding(horizontal = 18.dp, vertical = 10.dp),
        verticalArrangement = Arrangement.Center,
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            when {
                leading != null -> leading()
                icon != null -> Icon(icon, null, Modifier.size(22.dp), tint = c.pet.petDeep)
            }
            Column(Modifier.weight(1f)) {
                Text(title, style = MaterialTheme.typography.titleSmall.copy(fontSize = 15.5.sp), color = c.ink)
                if (subtitle != null) Text(subtitle, style = MaterialTheme.typography.bodySmall, color = c.ink2, modifier = Modifier.padding(top = 1.dp))
            }
            trailing?.invoke(this)
            if (chevron) Icon(F1d0Icons.Chevron, null, Modifier.size(18.dp), tint = c.ink2)
        }
        below?.invoke(this)
    }
}

/** A [ListRow] with a [F1d0Switch]; the whole row toggles (single TalkBack target). */
@Composable
fun SwitchRow(
    title: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    modifier: Modifier = Modifier,
    subtitle: String? = null,
    icon: ImageVector? = null,
    leading: (@Composable () -> Unit)? = null,
    divider: Boolean = true,
    enabled: Boolean = true,
) {
    ListRow(
        title = title, subtitle = subtitle, icon = icon, leading = leading, divider = divider, enabled = enabled,
        modifier = modifier.toggleable(value = checked, enabled = enabled, role = Role.Switch, onValueChange = onCheckedChange),
        trailing = { SwitchVisual(checked) },
    )
}

/** The `.switch` of the mockup (52×32, pet-deep when on). Visual only: the row handles the toggle. */
@Composable
fun SwitchVisual(checked: Boolean) {
    val c = F1d0Theme.colors
    val x by animateFloatAsState(if (checked) 1f else 0f, tween(200), label = "switch")
    Box(
        Modifier.size(52.dp, 32.dp).clip(RoundedCornerShape(16.dp))
            .background(if (checked) c.pet.petDeep else Color(0xFFD9CDE4)),
    ) {
        Box(Modifier.offset(x = 4.dp + 20.dp * x, y = 4.dp).size(24.dp).clip(CircleShape).background(Color.White))
    }
}

// ---------------------------------------------------------------- inputs

/** `.seg`: segmented control, selected = pet-deep. */
@Composable
fun <T> Segmented(options: List<Pair<T, String>>, selected: T, onSelect: (T) -> Unit, modifier: Modifier = Modifier) {
    val c = F1d0Theme.colors
    Row(
        modifier.fillMaxWidth().clip(RoundedCornerShape(24.dp)).background(c.surface).padding(4.dp),
        horizontalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        options.forEach { (value, label) ->
            val on = value == selected
            Box(
                Modifier.weight(1f).heightIn(min = 48.dp).clip(RoundedCornerShape(20.dp))
                    .background(if (on) c.pet.petDeep else Color.Transparent)
                    .selectable(selected = on, role = Role.RadioButton, onClick = { onSelect(value) })
                    .padding(horizontal = 6.dp, vertical = 6.dp),
                contentAlignment = Alignment.Center,
            ) {
                Text(label, style = MaterialTheme.typography.labelMedium.copy(fontSize = 14.sp), color = if (on) Color.White else c.ink2, textAlign = TextAlign.Center)
            }
        }
    }
}

/** `.field`: label above a 52 dp rounded text field with a 2 dp border. */
@Composable
fun F1d0TextField(
    label: String,
    value: String,
    onValueChange: (String) -> Unit,
    modifier: Modifier = Modifier,
    placeholder: String? = null,
    supporting: String? = null,
    isError: Boolean = false,
    singleLine: Boolean = true,
    enabled: Boolean = true,
    keyboardOptions: KeyboardOptions = KeyboardOptions.Default,
    keyboardActions: KeyboardActions = KeyboardActions.Default,
    visualTransformation: VisualTransformation = VisualTransformation.None,
    trailing: (@Composable () -> Unit)? = null,
) {
    val c = F1d0Theme.colors
    Column(modifier.fillMaxWidth()) {
        Text(label, style = MaterialTheme.typography.labelMedium, color = c.ink2, modifier = Modifier.padding(start = 4.dp, end = 4.dp, bottom = 5.dp))
        OutlinedTextField(
            value = value, onValueChange = onValueChange, singleLine = singleLine, enabled = enabled, isError = isError,
            placeholder = placeholder?.let { { Text(it, style = MaterialTheme.typography.bodyLarge, color = c.ink2.copy(alpha = .6f)) } },
            textStyle = MaterialTheme.typography.bodyLarge.copy(color = c.ink),
            shape = RoundedCornerShape(18.dp),
            keyboardOptions = keyboardOptions, keyboardActions = keyboardActions, visualTransformation = visualTransformation,
            trailingIcon = trailing,
            colors = OutlinedTextFieldDefaults.colors(
                unfocusedBorderColor = c.line, focusedBorderColor = c.pet.petDeep,
                unfocusedContainerColor = Color.White, focusedContainerColor = Color.White, disabledContainerColor = Color.White,
                errorBorderColor = c.danger, cursorColor = c.pet.petDeep,
            ),
            modifier = Modifier.fillMaxWidth().heightIn(min = 52.dp),
        )
        if (supporting != null) {
            Text(supporting, style = MaterialTheme.typography.bodySmall, color = if (isError) c.danger else c.ink2, modifier = Modifier.padding(start = 4.dp, top = 4.dp))
        }
    }
}

/** Slider tinted with the pet colour (brightness). */
@Composable
fun PetSlider(value: Float, onValueChange: (Float) -> Unit, onValueChangeFinished: () -> Unit, valueRange: ClosedFloatingPointRange<Float>, label: String, modifier: Modifier = Modifier) {
    val c = F1d0Theme.colors
    Slider(
        value = value, onValueChange = onValueChange, onValueChangeFinished = onValueChangeFinished, valueRange = valueRange,
        colors = SliderDefaults.colors(thumbColor = c.pet.petDeep, activeTrackColor = c.pet.petDeep, inactiveTrackColor = c.pet.petSoft),
        modifier = modifier.fillMaxWidth().heightIn(min = 48.dp).semantics { contentDescription = label },
    )
}

// ---------------------------------------------------------------- pet bits

/** `.chip`: white 32 dp pill with a leading icon or a status dot. */
@Composable
fun StatusChip(text: String, modifier: Modifier = Modifier, icon: ImageVector? = null, dot: Color? = null, background: Color = F1d0Theme.colors.surface) {
    Row(
        modifier.height(32.dp).clip(F1d0Shapes.Chip).background(background).padding(horizontal = 12.dp),
        verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        if (icon != null) Icon(icon, null, Modifier.size(16.dp), tint = F1d0Theme.colors.ink)
        if (dot != null) Box(Modifier.size(9.dp).clip(CircleShape).background(dot))
        Text(text, style = MaterialTheme.typography.labelMedium, color = F1d0Theme.colors.ink, maxLines = 1)
    }
}

/**
 * Jelly need bar (`.bar`): 16 dp pill on white with a 2 dp line ring, coloured fill with a light
 * reflection, filled with a little overshoot when the value changes. Exposed as a progress bar
 * to TalkBack ("Energia 72 su 100").
 */
@Composable
fun JellyBar(value: Int, color: Color, accessibilityLabel: String, modifier: Modifier = Modifier, height: Dp = 16.dp, animate: Boolean = true) {
    val c = F1d0Theme.colors
    val target = value.coerceIn(0, 100) / 100f
    val f by animateFloatAsState(
        target,
        if (animate) spring(dampingRatio = .55f, stiffness = Spring.StiffnessLow) else tween(0),
        label = "jelly",
    )
    Box(
        modifier
            .fillMaxWidth()
            .height(height)
            .clip(F1d0Shapes.Bar)
            .background(c.surface)
            .border(BorderStroke(2.dp, c.line), F1d0Shapes.Bar)
            .clearAndSetSemantics {
                contentDescription = accessibilityLabel
                progressBarRangeInfo = ProgressBarRangeInfo(value.toFloat(), 0f..100f)
            },
    ) {
        BoxWithConstraints(Modifier.fillMaxHeight()) {
            val w = (maxWidth * f.coerceIn(0f, 1.05f)).coerceAtLeast(0.dp)
            Box(Modifier.width(w).fillMaxHeight().clip(F1d0Shapes.Bar).background(color)) {
                if (w > 16.dp) {
                    Box(Modifier.padding(start = 6.dp, end = 6.dp, top = 3.dp).fillMaxWidth().height(4.dp).clip(RoundedCornerShape(2.dp)).background(Color.White.copy(alpha = .45f)))
                }
            }
        }
    }
}

/** One `.need` row: round soft icon, label, jelly bar, value. */
@Composable
fun NeedRow(icon: ImageVector, label: String, value: Int, color: Color, barColor: Color, soft: Color, accessibilityLabel: String, modifier: Modifier = Modifier) {
    Row(modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        Box(Modifier.size(30.dp).clip(CircleShape).background(soft), contentAlignment = Alignment.Center) {
            Icon(icon, null, Modifier.size(18.dp), tint = color)
        }
        Text(label, style = MaterialTheme.typography.titleSmall, color = F1d0Theme.colors.ink, maxLines = 1, modifier = Modifier.widthIn(min = 84.dp, max = 110.dp))
        JellyBar(value, barColor, accessibilityLabel, Modifier.weight(1f))
        Text("$value", style = MaterialTheme.typography.labelMedium.copy(fontSize = 14.sp), color = F1d0Theme.colors.ink2, textAlign = TextAlign.End, modifier = Modifier.width(32.dp).clearAndSetSemantics {})
    }
}

/** Yellow `.banner` (offline, out of home…) with an optional action. */
@Composable
fun Banner(text: String, modifier: Modifier = Modifier, icon: ImageVector = F1d0Icons.WifiOff, actionLabel: String? = null, onAction: (() -> Unit)? = null) {
    Row(
        modifier.fillMaxWidth().clip(RoundedCornerShape(20.dp)).background(Color(0xFFFFF1C7)).padding(horizontal = 14.dp, vertical = 10.dp)
            .semantics(mergeDescendants = true) {},
        verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        Icon(icon, null, Modifier.size(22.dp), tint = Color(0xFF5E4300))
        Text(text, style = MaterialTheme.typography.labelMedium.copy(fontSize = 14.sp), color = Color(0xFF5E4300), modifier = Modifier.weight(1f))
        if (actionLabel != null && onAction != null) {
            Surface(onClick = onAction, shape = F1d0Shapes.Button, color = Color.White, contentColor = Color(0xFF5E4300), modifier = Modifier.heightIn(min = 48.dp)) {
                Box(Modifier.padding(horizontal = 14.dp), contentAlignment = Alignment.Center) {
                    Text(actionLabel, style = MaterialTheme.typography.labelMedium)
                }
            }
        }
    }
}

/** `.empty`: sad portrait + explanation + optional button. */
@Composable
fun EmptyState(text: String, modifier: Modifier = Modifier, art: (@Composable () -> Unit)? = null, actionLabel: String? = null, onAction: (() -> Unit)? = null) {
    Column(modifier.fillMaxWidth().padding(horizontal = 8.dp, vertical = 10.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        art?.invoke()
        Text(text, style = MaterialTheme.typography.bodyMedium, color = F1d0Theme.colors.ink2, textAlign = TextAlign.Center, modifier = Modifier.padding(top = 6.dp, bottom = 12.dp))
        if (actionLabel != null && onAction != null) PillButton(actionLabel, onAction)
    }
}

/** Selectable tile with a pressed ring (`aria-pressed`): mood grid, animals. */
@Composable
fun SelectableTile(
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    shape: Shape = RoundedCornerShape(24.dp),
    background: Color = F1d0Theme.colors.surface,
    enabled: Boolean = true,
    contentPadding: PaddingValues = PaddingValues(8.dp),
    content: @Composable ColumnScope.() -> Unit,
) {
    val c = F1d0Theme.colors
    Column(
        modifier
            .clip(shape)
            .background(if (selected) c.pet.petSoft else background)
            .then(if (selected) Modifier.border(3.dp, c.pet.petDeep, shape) else Modifier)
            .selectable(selected = selected, enabled = enabled, role = Role.RadioButton, onClick = onClick)
            .alpha(if (enabled) 1f else .5f)
            .padding(contentPadding),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(2.dp),
        content = content,
    )
}

/** Step dots of the onboarding (`.steps`). */
@Composable
fun StepDots(total: Int, current: Int, modifier: Modifier = Modifier) {
    Row(modifier.fillMaxWidth().clearAndSetSemantics { stateDescription = "$current/$total" }, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        repeat(total) { i ->
            Box(Modifier.weight(1f).height(6.dp).clip(RoundedCornerShape(3.dp)).background(if (i < current) F1d0Theme.colors.pet.petDeep else F1d0Theme.colors.line))
        }
    }
}

@Composable
fun VSpace(h: Dp) = Spacer(Modifier.height(h))
