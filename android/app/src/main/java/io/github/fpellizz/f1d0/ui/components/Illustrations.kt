package io.github.fpellizz.f1d0.ui.components

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.PathParser
import androidx.compose.ui.unit.dp
import io.github.fpellizz.f1d0.ui.components.F1d0Icons.circlePath
import io.github.fpellizz.f1d0.ui.components.F1d0Icons.rectPath

/**
 * Coloured 64×64 illustrations of the three big dashboard buttons and the Cuddle button
 * (mockup `ill-play`, `ill-mood`, `ill-anim`, `ill-pet`). Draw them with `Image`, not `Icon`.
 */
object Illustrations {

    private class Spec {
        val ops = mutableListOf<ImageVector.Builder.() -> Unit>()
        fun fill(d: String, color: Long, alpha: Float = 1f) {
            ops += { addPath(PathParser().parsePathString(d).toNodes(), fill = SolidColor(Color(color)), fillAlpha = alpha) }
        }
        fun stroke(d: String, color: Long, width: Float) {
            ops += {
                addPath(
                    PathParser().parsePathString(d).toNodes(),
                    stroke = SolidColor(Color(color)), strokeLineWidth = width, strokeLineCap = StrokeCap.Round,
                )
            }
        }
    }

    private fun ill(name: String, block: Spec.() -> Unit): ImageVector {
        val s = Spec().apply(block)
        return ImageVector.Builder(name, 64.dp, 64.dp, 64f, 64f).apply { s.ops.forEach { it() } }.build()
    }

    val Play = ill("ill_play") {
        fill(circlePath(32f, 34f, 22f), 0xFFFFFFFF, .18f)
        fill("M32 50S14 39 14 26a9 9 0 0 1 18-3 9 9 0 0 1 18 3c0 13-18 24-18 24z", 0xFFFFB3C7)
        stroke("M25 24c2-3 5-3 7 0", 0xFFFFFFFF, 3f)
        fill(circlePath(50f, 48f, 9f), 0xFFFFD23F)
        stroke("M42 46c5 1 11 1 16 0", 0xFFC98A00, 2.4f)
    }

    val Mood = ill("ill_mood") {
        fill(circlePath(26f, 30f, 17f), 0xFFFFFFFF)
        stroke("M19 27v2M33 27v2", 0xFF8E1F45, 3.4f)
        stroke("M20 35c3 4 9 4 12 0", 0xFF8E1F45, 3f)
        fill(circlePath(44f, 40f, 13f), 0xFFFF8FB0)
        stroke("M39 37.5h3M46 37.5h3M40 45c2.5-2 5.5-2 8 0", 0xFFFFFFFF, 2.8f)
    }

    val Anim = ill("ill_anim") {
        fill(rectPath(10f, 16f, 34f, 38f, 9f), 0xFFFFFFFF)
        fill(circlePath(21f, 32f, 3f), 0xFF0F5676)
        fill(circlePath(33f, 32f, 3f), 0xFF0F5676)
        stroke("M22 41c3 2 7 2 10 0", 0xFF0F5676, 2.8f)
        fill("M50 10l2.5 5 5 2.5-5 2.5L50 25l-2.5-5-5-2.5 5-2.5z", 0xFF4FB7E8)
        fill(circlePath(54f, 36f, 3f), 0xFFFFD23F)
    }

    val Pet = ill("ill_pet") {
        fill("M32 54S10 41 10 25a11 11 0 0 1 22-4 11 11 0 0 1 22 4c0 16-22 29-22 29z", 0xFFFFFFFF)
        stroke("M22 30c2 2 4 2 6 0M36 30c2 2 4 2 6 0", 0xFFE8436A, 3f)
        stroke("M28 38c2.5 2 5.5 2 8 0", 0xFFE8436A, 3f)
    }
}
