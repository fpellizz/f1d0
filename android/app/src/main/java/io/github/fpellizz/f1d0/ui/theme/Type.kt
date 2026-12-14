package io.github.fpellizz.f1d0.ui.theme

import androidx.compose.material3.Typography
import androidx.compose.ui.text.ExperimentalTextApi
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontVariation
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp
import io.github.fpellizz.f1d0.R

/**
 * Nunito (SIL OFL 1.1, variable `wght` axis, res/font/nunito.ttf; licence in
 * assets/licenses/nunito-OFL.txt). Weights: 700 text, 800 labels, 900 titles (ux.md §1).
 */
@OptIn(ExperimentalTextApi::class)
private fun nunito(weight: Int) = Font(
    R.font.nunito,
    weight = FontWeight(weight),
    variationSettings = FontVariation.Settings(FontVariation.weight(weight)),
)

val Nunito = FontFamily(nunito(400), nunito(600), nunito(700), nunito(800), nunito(900))

private val Bold = FontWeight(700)
private val ExtraBold = FontWeight(800)
private val Black = FontWeight(900)

/** Material type scale mapped onto Nunito. */
val F1d0Typography = Typography(
    displayLarge = TextStyle(fontFamily = Nunito, fontWeight = Black, fontSize = 44.sp, lineHeight = 48.sp),
    displayMedium = TextStyle(fontFamily = Nunito, fontWeight = Black, fontSize = 36.sp, lineHeight = 40.sp),
    displaySmall = TextStyle(fontFamily = Nunito, fontWeight = Black, fontSize = 30.sp, lineHeight = 36.sp),
    headlineLarge = TextStyle(fontFamily = Nunito, fontWeight = Black, fontSize = 28.sp, lineHeight = 34.sp),
    headlineMedium = TextStyle(fontFamily = Nunito, fontWeight = Black, fontSize = 24.sp, lineHeight = 30.sp),
    headlineSmall = TextStyle(fontFamily = Nunito, fontWeight = Black, fontSize = 21.sp, lineHeight = 27.sp),
    titleLarge = TextStyle(fontFamily = Nunito, fontWeight = Black, fontSize = 20.sp, lineHeight = 26.sp),
    titleMedium = TextStyle(fontFamily = Nunito, fontWeight = Black, fontSize = 17.sp, lineHeight = 23.sp),
    titleSmall = TextStyle(fontFamily = Nunito, fontWeight = ExtraBold, fontSize = 15.sp, lineHeight = 20.sp),
    bodyLarge = TextStyle(fontFamily = Nunito, fontWeight = Bold, fontSize = 16.sp, lineHeight = 23.sp),
    bodyMedium = TextStyle(fontFamily = Nunito, fontWeight = Bold, fontSize = 14.5.sp, lineHeight = 21.sp),
    bodySmall = TextStyle(fontFamily = Nunito, fontWeight = Bold, fontSize = 13.sp, lineHeight = 18.sp),
    labelLarge = TextStyle(fontFamily = Nunito, fontWeight = Black, fontSize = 15.5.sp, lineHeight = 20.sp),
    labelMedium = TextStyle(fontFamily = Nunito, fontWeight = ExtraBold, fontSize = 13.5.sp, lineHeight = 18.sp),
    labelSmall = TextStyle(fontFamily = Nunito, fontWeight = ExtraBold, fontSize = 12.sp, lineHeight = 16.sp),
)

/** Extra styles not in the Material scale. */
object F1d0TextStyles {
    /** Pet name on the dashboard: 36 sp / 900. */
    val PetName = TextStyle(fontFamily = Nunito, fontWeight = Black, fontSize = 36.sp, lineHeight = 40.sp)

    /** Big numbers of the memories counters. */
    val Counter = TextStyle(fontFamily = Nunito, fontWeight = Black, fontSize = 26.sp, lineHeight = 30.sp)
}
