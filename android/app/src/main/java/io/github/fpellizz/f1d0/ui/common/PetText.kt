package io.github.fpellizz.f1d0.ui.common

import androidx.compose.runtime.Composable
import androidx.compose.ui.res.stringResource
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.PetStatus

/** Illustration mood: asleep / napping show the sleepy face (firmware draws closed eyes). */
fun PetStatus.artMood(): Mood = if (asleep || napping) Mood.SLEEPY else mood

/** Mood chip text: "Dorme", "Pisolino", or the mood label (+ "· fisso" when forced). */
@Composable
fun moodChipText(status: PetStatus): String {
    val sex = status.config.sex
    return when {
        status.asleep -> stringResource(R.string.mood_asleep)
        status.napping -> stringResource(R.string.mood_napping)
        status.isManualMood -> stringResource(R.string.mood_fixed, stringResource(status.mood.labelRes(sex)))
        else -> stringResource(status.mood.labelRes(sex))
    }
}

/** TalkBack text of a portrait: "Luna, gatta, felice" (ux.md §5). */
@Composable
fun portraitDescription(name: String, animal: Animal, sex: PetSex, mood: Mood): String {
    val a = stringResource(animal.labelRes(sex)).lowercase()
    val m = stringResource(mood.labelRes(sex)).lowercase()
    return "$name, $a, $m"
}
