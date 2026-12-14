package io.github.fpellizz.f1d0.ui.components

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.ui.theme.F1d0Shapes
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme

/** A link shown by [PlaceholderScreen] to exercise the navigation graph. */
data class PlaceholderLink(val label: String, val onClick: () -> Unit)

/** Temporary screen: title, what will go here, and buttons to the next destinations. */
@Composable
fun PlaceholderScreen(
    title: String,
    description: String,
    onBack: (() -> Unit)?,
    links: List<PlaceholderLink> = emptyList(),
    onMenu: ((KebabItem) -> Unit)? = null,
) {
    Column(Modifier.fillMaxSize().background(F1d0Theme.colors.background)) {
        F1d0TopBar(title = title, onBack = onBack, onMenu = onMenu)
        Column(
            Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(20.dp)
                .navigationBarsPadding(),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            Column(
                Modifier.fillMaxWidth().background(F1d0Theme.colors.surface, F1d0Shapes.Card).padding(18.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                Text(stringResource(R.string.placeholder_todo), style = MaterialTheme.typography.labelMedium, color = F1d0Theme.colors.pet.petDeep)
                Text(description, style = MaterialTheme.typography.bodyMedium, color = F1d0Theme.colors.ink2)
            }
            links.forEach { link ->
                Button(onClick = link.onClick, shape = F1d0Shapes.Button, modifier = Modifier.fillMaxWidth().heightIn(min = 48.dp)) {
                    Text(link.label)
                }
            }
        }
    }
}
