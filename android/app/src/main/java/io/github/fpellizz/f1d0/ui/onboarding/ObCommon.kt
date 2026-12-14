package io.github.fpellizz.f1d0.ui.onboarding

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.em
import androidx.compose.ui.unit.sp
import io.github.fpellizz.f1d0.ui.components.StepDots
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme

/** `.ob h1`: 34 sp / 900, tight leading. */
@Composable
internal fun ObTitle(text: String, modifier: Modifier = Modifier) {
    Text(
        text,
        style = MaterialTheme.typography.displayMedium.copy(fontSize = 34.sp, lineHeight = 36.sp, letterSpacing = (-0.02).em),
        color = F1d0Theme.colors.ink,
        modifier = modifier.semantics { heading() },
    )
}

/** `.ob p`: 16 sp / 700, ink-2. */
@Composable
internal fun ObText(text: String, modifier: Modifier = Modifier) {
    Text(text, style = MaterialTheme.typography.bodyLarge, color = F1d0Theme.colors.ink2, modifier = modifier)
}

/**
 * `.ob` without a top bar (Welcome, Done): optional step dots, an art area that takes the free
 * height, then title / text / button in [bottom].
 */
@Composable
internal fun ObFullScreen(
    stepCurrent: Int?,
    art: @Composable BoxScope.() -> Unit,
    bottom: @Composable ColumnScope.() -> Unit,
) {
    Column(
        Modifier
            .fillMaxSize()
            .background(F1d0Theme.colors.background)
            .statusBarsPadding()
            .navigationBarsPadding()
            .padding(start = 24.dp, end = 24.dp, top = 24.dp, bottom = 28.dp),
    ) {
        if (stepCurrent != null) StepDots(total = 4, current = stepCurrent, modifier = Modifier.padding(bottom = 18.dp))
        Box(Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center, content = art)
        Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(10.dp), content = bottom)
    }
}
