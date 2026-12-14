package io.github.fpellizz.f1d0.ui.theme

import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Shapes
import androidx.compose.ui.unit.dp

/**
 * Shapes (ux.md §1): big regular radii for settings-like things, slightly IRREGULAR radii
 * ("cushion") only for things that belong to the pet (portrait, Cuddle button, the 3 big buttons).
 */
object F1d0Shapes {
    /** Portrait cushion (CSS `44px 52px 48px 56px`). */
    val Cushion = RoundedCornerShape(topStart = 44.dp, topEnd = 52.dp, bottomEnd = 48.dp, bottomStart = 56.dp)

    /** Big dashboard buttons (`.cushion`: 30 34 28 36). */
    val CushionButton = RoundedCornerShape(topStart = 30.dp, topEnd = 34.dp, bottomEnd = 28.dp, bottomStart = 36.dp)

    val Card = RoundedCornerShape(26.dp)
    val Button = RoundedCornerShape(24.dp)
    val Chip = RoundedCornerShape(16.dp)
    val Row = RoundedCornerShape(20.dp)
    val Menu = RoundedCornerShape(22.dp)
    val Sheet = RoundedCornerShape(topStart = 32.dp, topEnd = 32.dp)
    /** Speech bubble of the Play screen (tail bottom-left). */
    val Bubble = RoundedCornerShape(topStart = 22.dp, topEnd = 22.dp, bottomEnd = 22.dp, bottomStart = 6.dp)
    /** Jelly need bars. */
    val Bar = RoundedCornerShape(9.dp)
}

val F1d0MaterialShapes = Shapes(
    extraSmall = RoundedCornerShape(10.dp),
    small = RoundedCornerShape(14.dp),
    medium = RoundedCornerShape(20.dp),
    large = RoundedCornerShape(26.dp),
    extraLarge = RoundedCornerShape(32.dp),
)
