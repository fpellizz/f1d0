package io.github.fpellizz.f1d0.ui.theme

import androidx.compose.runtime.Immutable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.graphics.luminance

/** Fixed palette of the mockup (docs/app/mockup/index.html `:root`). */
object F1d0Palette {
    val Background = Color(0xFFFFF1F6)   // strawberry milk
    val Surface = Color(0xFFFFFFFF)
    val Ink = Color(0xFF34214A)          // plum, never black
    val Ink2 = Color(0xFF6E5A84)
    val Line = Color(0xFFEADCF0)
    val Energy = Color(0xFF1FA67A)
    val EnergySoft = Color(0xFFD9F6EA)
    val Love = Color(0xFFE8436A)
    val LoveSoft = Color(0xFFFFE0E8)
    /** Fun / play. The mockup uses #C98A00 for text-safe contrast, ux.md lists #F5B800 for fills. */
    val Fun = Color(0xFFC98A00)
    val FunBright = Color(0xFFF5B800)
    val FunSoft = Color(0xFFFFF1C7)
    val Danger = Color(0xFFC62F45)
    val Warning = Color(0xFFFFE7A3)

    /** Default pet colour (`FACE_PURPLE`). */
    val DefaultPet = Color(0xFFB15CFF)

    /** The 10 preset dots of the colour picker (`COLORS` in firmware/main/web/index.html). */
    val PetPresets = listOf(
        0xB15CFF, 0x4F8CFF, 0x2FD4E8, 0x3DE0A0, 0x9BE33A,
        0xFFD23F, 0xFF8A2B, 0xFF5A5F, 0xFF6FC8, 0xF2F2F7,
    )
}

/**
 * Colours derived from the pet colour (`--pet`, `--pet-deep`, `--pet-soft`):
 * - [pet]: as chosen on the board;
 * - [petDeep]: darkened until white text on it reaches 4.5:1 (buttons, accent text);
 * - [petSoft]: very light tint for backgrounds.
 */
@Immutable
data class PetColors(val pet: Color, val petDeep: Color, val petSoft: Color, val onPetDeep: Color = Color.White) {
    companion object {
        fun from(rgb: Int): PetColors = from(Color(0xFF000000.toInt() or rgb))

        fun from(pet: Color): PetColors {
            var deep = pet
            var i = 0
            while (contrast(Color.White, deep) < 4.5f && i < 40) {
                deep = lerp(deep, Color.Black, 0.06f)
                i++
            }
            return PetColors(pet = pet, petDeep = deep, petSoft = lerp(pet, Color.White, 0.85f))
        }

        fun contrast(a: Color, b: Color): Float {
            val la = a.luminance() + 0.05f
            val lb = b.luminance() + 0.05f
            return if (la > lb) la / lb else lb / la
        }
    }
}

/** All theme colours, available as `F1d0Theme.colors`. */
@Immutable
data class F1d0Colors(
    val background: Color = F1d0Palette.Background,
    val surface: Color = F1d0Palette.Surface,
    val ink: Color = F1d0Palette.Ink,
    val ink2: Color = F1d0Palette.Ink2,
    val line: Color = F1d0Palette.Line,
    val energy: Color = F1d0Palette.Energy,
    val energySoft: Color = F1d0Palette.EnergySoft,
    val love: Color = F1d0Palette.Love,
    val loveSoft: Color = F1d0Palette.LoveSoft,
    val fun_: Color = F1d0Palette.Fun,
    val funBright: Color = F1d0Palette.FunBright,
    val funSoft: Color = F1d0Palette.FunSoft,
    val danger: Color = F1d0Palette.Danger,
    val warning: Color = F1d0Palette.Warning,
    val pet: PetColors = PetColors.from(F1d0Palette.DefaultPet),
)
