package io.github.fpellizz.f1d0.ui.components

import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.ui.theme.F1d0Shapes
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme

/** Destinations of the kebab menu (ux.md §2: Settings · Memories · Info · User). */
enum class KebabItem(val label: Int, val icon: ImageVector) {
    SETTINGS(R.string.menu_settings, F1d0Icons.Gear),
    MEMORIES(R.string.menu_memories, F1d0Icons.Book),
    INFO(R.string.menu_info, F1d0Icons.Info),
    USER(R.string.menu_user, F1d0Icons.User),
}

/**
 * Top bar of every screen (`.appbar`): back arrow (or a custom [leading] slot, e.g. the pet
 * switcher on the dashboard), a 22 sp / 900 title, and the kebab menu when [onMenu] is set.
 */
@Composable
fun F1d0TopBar(
    title: String?,
    modifier: Modifier = Modifier,
    onBack: (() -> Unit)? = null,
    onMenu: ((KebabItem) -> Unit)? = null,
    leading: (@Composable RowScope.() -> Unit)? = null,
) {
    Row(
        modifier
            .fillMaxWidth()
            .statusBarsPadding()
            .heightIn(min = 64.dp)
            .padding(start = 12.dp, end = 12.dp, top = 6.dp, bottom = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        when {
            leading != null -> leading()
            onBack != null -> RoundIconButton(F1d0Icons.Back, stringResource(R.string.action_back), onBack)
            else -> Spacer(Modifier.width(8.dp))
        }
        if (title != null) {
            Text(
                title,
                style = MaterialTheme.typography.headlineSmall.copy(fontSize = 22.sp),
                color = F1d0Theme.colors.ink,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f).padding(start = 6.dp).semantics { heading() },
            )
        } else {
            Spacer(Modifier.weight(1f))
        }
        if (onMenu != null) KebabMenu(onMenu)
    }
}

@Composable
fun KebabMenu(onSelect: (KebabItem) -> Unit) {
    var open by remember { mutableStateOf(false) }
    RoundIconButton(F1d0Icons.Dots, stringResource(R.string.action_more), { open = true })
    DropdownMenu(
        expanded = open,
        onDismissRequest = { open = false },
        shape = F1d0Shapes.Menu,
        containerColor = F1d0Theme.colors.surface,
        modifier = Modifier.width(230.dp),
    ) {
        KebabItem.entries.forEach { item ->
            DropdownMenuItem(
                text = { Text(stringResource(item.label), style = MaterialTheme.typography.titleSmall.copy(fontSize = 16.sp), color = F1d0Theme.colors.ink) },
                leadingIcon = { Icon(item.icon, null, Modifier.size(22.dp), tint = F1d0Theme.colors.pet.petDeep) },
                onClick = { open = false; onSelect(item) },
                modifier = Modifier.heightIn(min = 52.dp),
            )
        }
    }
}
