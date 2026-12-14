package io.github.fpellizz.f1d0.ui.theme

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.tween
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.ReadOnlyComposable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Color

val LocalF1d0Colors = staticCompositionLocalOf { F1d0Colors() }

/**
 * App theme. [petColor] (0xRRGGBB, `cfg.color` of the selected pet) drives the accent:
 * changing the pet recolours the app (ux.md §1). Light only, as the mockup.
 */
@Composable
fun F1d0Theme(petColor: Int = 0xB15CFF, content: @Composable () -> Unit) {
    val target = PetColors.from(petColor)
    val pet by animateColorAsState(target.pet, tween(400), label = "pet")
    val deep by animateColorAsState(target.petDeep, tween(400), label = "petDeep")
    val soft by animateColorAsState(target.petSoft, tween(400), label = "petSoft")
    val colors = F1d0Colors(pet = PetColors(pet, deep, soft))

    val scheme = lightColorScheme(
        primary = colors.pet.petDeep,
        onPrimary = colors.pet.onPetDeep,
        primaryContainer = colors.pet.petSoft,
        onPrimaryContainer = colors.pet.petDeep,
        secondary = colors.love,
        onSecondary = Color.White,
        secondaryContainer = colors.loveSoft,
        onSecondaryContainer = colors.ink,
        tertiary = colors.energy,
        onTertiary = Color.White,
        tertiaryContainer = colors.energySoft,
        onTertiaryContainer = colors.ink,
        background = colors.background,
        onBackground = colors.ink,
        surface = colors.surface,
        onSurface = colors.ink,
        surfaceVariant = colors.pet.petSoft,
        onSurfaceVariant = colors.ink2,
        surfaceContainerLowest = colors.surface,
        surfaceContainerLow = colors.surface,
        surfaceContainer = colors.surface,
        surfaceContainerHigh = colors.surface,
        surfaceContainerHighest = colors.line,
        outline = colors.line,
        outlineVariant = colors.line,
        error = colors.danger,
        onError = Color.White,
    )

    CompositionLocalProvider(LocalF1d0Colors provides colors) {
        MaterialTheme(colorScheme = scheme, typography = F1d0Typography, shapes = F1d0MaterialShapes, content = content)
    }
}

/** Accessors: `F1d0Theme.colors.pet.petDeep`, `F1d0Theme.colors.energy`… */
object F1d0Theme {
    val colors: F1d0Colors
        @Composable @ReadOnlyComposable get() = LocalF1d0Colors.current
}
