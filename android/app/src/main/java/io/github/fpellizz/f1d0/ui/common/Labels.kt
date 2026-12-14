package io.github.fpellizz.f1d0.ui.common

import android.content.Context
import androidx.annotation.StringRes
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.LifeStage
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.Scene
import io.github.fpellizz.f1d0.core.model.SceneGroup
import io.github.fpellizz.f1d0.core.model.Traits
import io.github.fpellizz.f1d0.core.model.WeatherKind

/*
 * Labels of the domain enums. Italian labels agree with the sex of the pet (ux.md §6):
 * FEMALE → feminine, MALE and UNSET → masculine (as the firmware does). English ignores it.
 */

private val PetSex.f get() = this == PetSex.FEMALE

@StringRes
fun Animal.labelRes(sex: PetSex = PetSex.UNSET): Int = when (this) {
    Animal.CAT -> if (sex.f) R.string.animal_cat_f else R.string.animal_cat_m
    Animal.DOG -> if (sex.f) R.string.animal_dog_f else R.string.animal_dog_m
    Animal.CHICK -> if (sex.f) R.string.animal_chick_f else R.string.animal_chick_m
    Animal.KOALA -> R.string.animal_koala
    Animal.MONKEY -> R.string.animal_monkey
    Animal.BUNNY -> if (sex.f) R.string.animal_bunny_f else R.string.animal_bunny_m
    Animal.PANDA -> R.string.animal_panda
    Animal.HAMSTER -> if (sex.f) R.string.animal_hamster_f else R.string.animal_hamster_m
    Animal.FOX -> R.string.animal_fox
    Animal.BEAR -> if (sex.f) R.string.animal_bear_f else R.string.animal_bear_m
    Animal.PENGUIN -> if (sex.f) R.string.animal_penguin_f else R.string.animal_penguin_m
    Animal.PIGLET -> if (sex.f) R.string.animal_piglet_f else R.string.animal_piglet_m
}

@StringRes
fun Mood.labelRes(sex: PetSex = PetSex.UNSET): Int = when (this) {
    Mood.IDLE -> if (sex.f) R.string.mood_idle_f else R.string.mood_idle_m
    Mood.HAPPY -> R.string.mood_happy
    Mood.SURPRISED -> if (sex.f) R.string.mood_surprised_f else R.string.mood_surprised_m
    Mood.SLEEPY -> if (sex.f) R.string.mood_sleepy_f else R.string.mood_sleepy_m
    Mood.ANGRY -> if (sex.f) R.string.mood_angry_f else R.string.mood_angry_m
    Mood.SAD -> R.string.mood_sad
    Mood.WINK -> R.string.mood_wink
    Mood.SUSPICIOUS -> if (sex.f) R.string.mood_suspicious_f else R.string.mood_suspicious_m
    Mood.LOVE -> if (sex.f) R.string.mood_love_f else R.string.mood_love_m
}

/** Order of the 3×3 grid in Stati d'animo (mockup `MOODS`). */
val MOOD_GRID = listOf(
    Mood.IDLE, Mood.HAPPY, Mood.LOVE, Mood.SURPRISED, Mood.SLEEPY, Mood.SAD, Mood.ANGRY, Mood.WINK, Mood.SUSPICIOUS,
)

@StringRes
fun Scene.labelRes(): Int = when (this) {
    Scene.YAWN -> R.string.scene_yawn
    Scene.STRETCH -> R.string.scene_stretch
    Scene.LOOK_AROUND -> R.string.scene_look
    Scene.FLY -> R.string.scene_fly
    Scene.DOZE -> R.string.scene_doze
    Scene.DIZZY -> R.string.scene_dizzy
    Scene.SNEEZE -> R.string.scene_sneeze
    Scene.ROLL -> R.string.scene_roll
    Scene.READ -> R.string.scene_read
    Scene.FART -> R.string.scene_fart
    Scene.CONFETTI -> R.string.scene_confetti
    Scene.HICCUP -> R.string.scene_hiccup
    Scene.SHIVER -> R.string.scene_shiver
    Scene.DRINK -> R.string.scene_drink
    Scene.CUCKOO -> R.string.scene_cuckoo
    Scene.BUBBLE -> R.string.scene_bubble
    Scene.PEEK -> R.string.scene_peek
}

@StringRes
fun SceneGroup.labelRes(): Int = when (this) {
    SceneGroup.SLEEPY -> R.string.scene_group_sleepy
    SceneGroup.FUNNY -> R.string.scene_group_funny
    SceneGroup.CALM -> R.string.scene_group_calm
    SceneGroup.PARTY -> R.string.scene_group_party
}

/** Scenes grouped and ordered as in the mockup (ux.md §3.5). */
val SCENE_GROUPS: List<Pair<SceneGroup, List<Scene>>> = listOf(
    SceneGroup.SLEEPY to listOf(Scene.YAWN, Scene.STRETCH, Scene.DOZE),
    SceneGroup.FUNNY to listOf(Scene.SNEEZE, Scene.HICCUP, Scene.FART, Scene.DIZZY, Scene.ROLL, Scene.SHIVER),
    SceneGroup.CALM to listOf(Scene.LOOK_AROUND, Scene.READ, Scene.DRINK, Scene.BUBBLE, Scene.FLY, Scene.PEEK),
    SceneGroup.PARTY to listOf(Scene.CONFETTI, Scene.CUCKOO),
)

@StringRes
fun LifeStage.labelRes(sex: PetSex = PetSex.UNSET): Int = when (this) {
    LifeStage.PUPPY -> if (sex.f) R.string.stage_puppy_f else R.string.stage_puppy_m
    LifeStage.YOUNG -> R.string.stage_young
    LifeStage.ADULT -> if (sex.f) R.string.stage_adult_f else R.string.stage_adult_m
}

@StringRes
fun WeatherKind.labelRes(): Int = when (this) {
    WeatherKind.CLEAR -> R.string.weather_clear
    WeatherKind.CLOUDY -> R.string.weather_cloudy
    WeatherKind.FOG -> R.string.weather_fog
    WeatherKind.RAIN -> R.string.weather_rain
    WeatherKind.SNOW -> R.string.weather_snow
    WeatherKind.STORM -> R.string.weather_storm
    WeatherKind.UNKNOWN -> R.string.weather_unknown
}

/** One character axis: low label ↔ high label and the value 0–100. */
data class TraitAxis(@param:StringRes val low: Int, @param:StringRes val high: Int, val value: Int)

/** The 4 axes of `mind.c` (ux.md §3.6), labels agreed to the sex. */
fun Traits.axes(sex: PetSex): List<TraitAxis> {
    val f = sex.f
    return listOf(
        TraitAxis(if (f) R.string.trait_calm_f else R.string.trait_calm_m, R.string.trait_lively, liveliness),
        TraitAxis(R.string.trait_independent, if (f) R.string.trait_affectionate_f else R.string.trait_affectionate_m, affection),
        TraitAxis(if (f) R.string.trait_early_f else R.string.trait_early_m, if (f) R.string.trait_sleepy_f else R.string.trait_sleepy_m, sleepiness),
        TraitAxis(if (f) R.string.trait_lazy_f else R.string.trait_lazy_m, if (f) R.string.trait_curious_f else R.string.trait_curious_m, curiosity),
    )
}

/** Same thresholds as `mind_personality_text` (> 62 high, < 38 low, else omitted). */
fun characterText(context: Context, traits: Traits, sex: PetSex): String {
    val words = traits.axes(sex).mapNotNull { a ->
        when {
            a.value > 62 -> context.getString(a.high).lowercase()
            a.value < 38 -> context.getString(a.low).lowercase()
            else -> null
        }
    }
    return if (words.isEmpty()) context.getString(R.string.trait_balanced) else words.joinToString(", ")
}

/** Names of the 10 preset colours (TalkBack, `COLORS` of the mockup). */
@StringRes
fun presetColorName(rgb: Int): Int = when (rgb) {
    0xB15CFF -> R.string.color_violet
    0x4F8CFF -> R.string.color_blue
    0x2FD4E8 -> R.string.color_cyan
    0x3DE0A0 -> R.string.color_mint
    0x9BE33A -> R.string.color_lime
    0xFFD23F -> R.string.color_yellow
    0xFF8A2B -> R.string.color_orange
    0xFF5A5F -> R.string.color_coral
    0xFF6FC8 -> R.string.color_pink
    0xF2F2F7 -> R.string.color_white
    else -> R.string.color_custom
}
