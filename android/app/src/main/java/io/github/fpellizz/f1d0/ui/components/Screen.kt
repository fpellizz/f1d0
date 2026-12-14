package io.github.fpellizz.f1d0.ui.components

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.material3.pulltorefresh.PullToRefreshBox
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import io.github.fpellizz.f1d0.ui.common.UiText
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.emptyFlow

/**
 * Toast of the mockup (`.toast`): plum pill at the bottom, announced politely by TalkBack.
 * Driven by a [SnackbarHostState].
 */
@Composable
fun ToastHost(state: SnackbarHostState, modifier: Modifier = Modifier) {
    SnackbarHost(state, modifier.navigationBarsPadding().padding(bottom = 20.dp)) { data ->
        Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
            Text(
                data.visuals.message,
                style = MaterialTheme.typography.labelMedium.copy(fontSize = MaterialTheme.typography.bodyMedium.fontSize),
                color = androidx.compose.ui.graphics.Color.White,
                textAlign = TextAlign.Center,
                modifier = Modifier
                    .widthIn(max = 340.dp)
                    .clip(RoundedCornerShape(22.dp))
                    .background(F1d0Theme.colors.ink)
                    .padding(horizontal = 20.dp, vertical = 12.dp)
                    .semantics { liveRegion = LiveRegionMode.Polite },
            )
        }
    }
}

/** Show every [UiText] of [messages] in [state]. */
@Composable
fun CollectMessages(messages: Flow<UiText>, state: SnackbarHostState) {
    val context = LocalContext.current
    LaunchedEffect(messages) {
        messages.collect { state.showSnackbar(it.resolve(context)) }
    }
}

/**
 * Standard screen: top bar, optional [banner] (offline…), scrollable content padded 20 dp,
 * pull-to-refresh when [onRefresh] is set, toast host fed by [messages].
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun F1d0Screen(
    title: String?,
    modifier: Modifier = Modifier,
    onBack: (() -> Unit)? = null,
    onMenu: ((KebabItem) -> Unit)? = null,
    leading: (@Composable RowScope.() -> Unit)? = null,
    messages: Flow<UiText> = emptyFlow(),
    snackbar: SnackbarHostState = remember { SnackbarHostState() },
    refreshing: Boolean = false,
    onRefresh: (() -> Unit)? = null,
    banner: (@Composable () -> Unit)? = null,
    contentPadding: Boolean = true,
    content: @Composable ColumnScope.() -> Unit,
) {
    CollectMessages(messages, snackbar)
    Box(modifier.fillMaxSize().background(F1d0Theme.colors.background)) {
        Column(Modifier.fillMaxSize()) {
            F1d0TopBar(title = title, onBack = onBack, onMenu = onMenu, leading = leading)
            val body: @Composable () -> Unit = {
                Column(
                    Modifier
                        .fillMaxSize()
                        .verticalScroll(rememberScrollState())
                        .imePadding()
                        .navigationBarsPadding()
                        .then(if (contentPadding) Modifier.padding(horizontal = 20.dp) else Modifier),
                    verticalArrangement = Arrangement.spacedBy(14.dp),
                ) {
                    if (banner != null) banner()
                    content()
                    Spacer(Modifier.height(24.dp))
                }
            }
            if (onRefresh != null) {
                PullToRefreshBox(isRefreshing = refreshing, onRefresh = onRefresh, modifier = Modifier.fillMaxSize()) { body() }
            } else {
                body()
            }
        }
        ToastHost(snackbar, Modifier.align(Alignment.BottomCenter))
    }
}
