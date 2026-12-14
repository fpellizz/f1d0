package io.github.fpellizz.f1d0.ui.navigation

import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import android.content.Intent
import androidx.activity.ComponentActivity
import androidx.activity.compose.LocalActivity
import androidx.compose.runtime.DisposableEffect
import androidx.core.util.Consumer
import io.github.fpellizz.f1d0.update.UpdateCheckWorker
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import io.github.fpellizz.f1d0.core.pairing.QrPayload
import androidx.navigation.NavHostController
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.navigation
import androidx.navigation.NavDestination.Companion.hasRoute
import androidx.navigation.NavDestination.Companion.hierarchy
import androidx.navigation.toRoute
import io.github.fpellizz.f1d0.ui.AppUiState
import io.github.fpellizz.f1d0.ui.components.KebabItem
import io.github.fpellizz.f1d0.ui.cuddle.CuddleScreen
import io.github.fpellizz.f1d0.ui.dashboard.DashboardScreen
import io.github.fpellizz.f1d0.ui.info.InfoScreen
import io.github.fpellizz.f1d0.ui.info.UpdateScreen
import io.github.fpellizz.f1d0.ui.memories.MemoriesScreen
import io.github.fpellizz.f1d0.ui.moods.MoodsScreen
import io.github.fpellizz.f1d0.ui.onboarding.DoneScreen
import io.github.fpellizz.f1d0.ui.onboarding.FoundScreen
import io.github.fpellizz.f1d0.ui.onboarding.ManualAddressScreen
import io.github.fpellizz.f1d0.ui.onboarding.PermissionsScreen
import io.github.fpellizz.f1d0.ui.onboarding.ScanQrScreen
import io.github.fpellizz.f1d0.ui.onboarding.SetupWifiScreen
import io.github.fpellizz.f1d0.ui.onboarding.WelcomeScreen
import io.github.fpellizz.f1d0.ui.scenes.ScenesScreen
import io.github.fpellizz.f1d0.ui.settings.FriendsScreen
import io.github.fpellizz.f1d0.ui.settings.LanguageScreen
import io.github.fpellizz.f1d0.ui.settings.NightScreen
import io.github.fpellizz.f1d0.ui.settings.PlaceScreen
import io.github.fpellizz.f1d0.ui.settings.SettingsScreen
import io.github.fpellizz.f1d0.ui.settings.WifiNetworksScreen
import io.github.fpellizz.f1d0.ui.user.UserScreen

/**
 * Navigation graph (ux.md §2). No bottom bar: the dashboard is the hub, everything is one tap
 * away, Back always returns towards the dashboard. Horizontal push/pop transitions.
 */
@Composable
fun F1d0NavHost(nav: NavHostController, ui: AppUiState, startOnboarding: Boolean) {
    val back: () -> Unit = { if (!nav.popBackStack()) nav.navigate(Route.Dashboard) }
    val menu: (KebabItem) -> Unit = { item ->
        nav.navigate(
            when (item) {
                KebabItem.SETTINGS -> Route.Settings
                KebabItem.MEMORIES -> Route.Memories
                KebabItem.INFO -> Route.Info()
                KebabItem.USER -> Route.User
            },
        ) { launchSingleTop = true }
    }
    // "Aggiungi un F1d0" from the dashboard / Utente: straight to the scanner (onboarding graph).
    val addPet: () -> Unit = { nav.navigate(Route.ScanQr) { launchSingleTop = true } }
    // after pairing, or when the last pet is removed: reset the back stack
    val toDashboard: () -> Unit = { nav.navigate(Route.Dashboard) { popUpTo(nav.graph.id) { inclusive = true } } }
    val toOnboarding: () -> Unit = { nav.navigate(Route.OnboardingGraph) { popUpTo(nav.graph.id) { inclusive = true } } }

    // Intents that open a screen: a pairing QR read by the camera app (f1d0://p?…, manifest
    // intent filter) and the daily update check notification (Info → app update, ux.md §3.8).
    val activity = LocalActivity.current
    val handleIntent: (Intent) -> Unit = { intent ->
        val uri = intent.data?.toString()
        if (uri != null && uri.startsWith("f1d0:", ignoreCase = true)) {
            val host = (QrPayload.parse(uri) as? QrPayload.AppPairing)?.host?.let { "$it.local" } ?: ""
            intent.data = null
            nav.navigate(Route.Found(address = host, pairingUri = uri))
        } else if (intent.getBooleanExtra(UpdateCheckWorker.EXTRA_OPEN_UPDATE, false) && ui.pets.isNotEmpty()) {
            intent.removeExtra(UpdateCheckWorker.EXTRA_OPEN_UPDATE)
            nav.navigate(Route.Info(focusApp = true)) { launchSingleTop = true }
        }
    }
    LaunchedEffect(Unit) { activity?.intent?.let(handleIntent) }
    DisposableEffect(activity) {
        val owner = activity as? ComponentActivity
        val listener = Consumer<Intent> { handleIntent(it) }
        owner?.addOnNewIntentListener(listener)
        onDispose { owner?.removeOnNewIntentListener(listener) }
    }

    // every pet removed (from Utente or elsewhere): back to the onboarding
    val noPets = !ui.loading && ui.pets.isEmpty()
    LaunchedEffect(noPets) {
        val inOnboarding = nav.currentDestination?.hierarchy?.any { it.hasRoute(Route.OnboardingGraph::class) } ?: true
        if (noPets && !inOnboarding) toOnboarding()
    }

    NavHost(
        navController = nav,
        startDestination = if (startOnboarding) Route.OnboardingGraph else Route.Dashboard,
        enterTransition = { slideInHorizontally { it } },
        exitTransition = { slideOutHorizontally { -it / 3 } },
        popEnterTransition = { slideInHorizontally { -it / 3 } },
        popExitTransition = { slideOutHorizontally { it } },
    ) {
        navigation<Route.OnboardingGraph>(startDestination = Route.Welcome) {
            composable<Route.Welcome> { WelcomeScreen(onStart = { nav.navigate(Route.ScanQr) }) }
            composable<Route.ScanQr> {
                ScanQrScreen(
                    onBack = back,
                    onManual = { nav.navigate(Route.ManualAddress) },
                    onPairingQr = { uri ->
                        val host = (QrPayload.parse(uri) as? QrPayload.AppPairing)?.host?.let { "$it.local" } ?: ""
                        nav.navigate(Route.Found(address = host, pairingUri = uri))
                    },
                    onWebQr = { nav.navigate(Route.Found(it)) },
                    onSetupWifiQr = { nav.navigate(Route.SetupWifi(it)) },
                )
            }
            composable<Route.ManualAddress> { ManualAddressScreen(onBack = back, onFound = { nav.navigate(Route.Found(it)) }) }
            composable<Route.Found> { entry ->
                val r = entry.toRoute<Route.Found>()
                FoundScreen(address = r.address, pairingUri = r.pairingUri, onBack = back, onPaired = { nav.navigate(Route.Permissions) })
            }
            composable<Route.SetupWifi> { entry ->
                val r = entry.toRoute<Route.SetupWifi>()
                SetupWifiScreen(setupSsid = r.setupSsid, onBack = back, onJoined = { nav.navigate(Route.Permissions) })
            }
            composable<Route.Permissions> { PermissionsScreen(onBack = back, onNext = { nav.navigate(Route.Done) }) }
            composable<Route.Done> { DoneScreen(onFinish = toDashboard) }
        }

        composable<Route.Dashboard> {
            DashboardScreen(
                onCuddle = { nav.navigate(Route.Cuddle) },
                onMoods = { nav.navigate(Route.Moods) },
                onScenes = { nav.navigate(Route.Scenes) },
                onMemories = { nav.navigate(Route.Memories) { launchSingleTop = true } },
                onMenu = menu,
                onAddPet = addPet,
            )
        }
        composable<Route.Cuddle> { CuddleScreen(onBack = back) }
        composable<Route.Moods> { MoodsScreen(onBack = back) }
        composable<Route.Scenes> { ScenesScreen(onBack = back) }
        composable<Route.Memories> { MemoriesScreen(onBack = back) }

        composable<Route.Settings> {
            SettingsScreen(
                onBack = back,
                onNight = { nav.navigate(Route.SettingsNight) },
                onPlace = { nav.navigate(Route.SettingsPlace) },
                onLanguage = { nav.navigate(Route.SettingsLanguage) },
                onWifi = { nav.navigate(Route.SettingsWifi) },
                onFriends = { nav.navigate(Route.SettingsFriends) },
                onPhone = { nav.navigate(Route.User) { launchSingleTop = true } },
            )
        }
        composable<Route.SettingsNight> { NightScreen(onBack = back) }
        composable<Route.SettingsPlace> { PlaceScreen(onBack = back) }
        composable<Route.SettingsLanguage> { LanguageScreen(onBack = back) }
        composable<Route.SettingsWifi> { WifiNetworksScreen(onBack = back) }
        composable<Route.SettingsFriends> { FriendsScreen(onBack = back) }

        composable<Route.Info> { entry ->
            val r = entry.toRoute<Route.Info>()
            InfoScreen(onBack = back, onUpdate = { nav.navigate(Route.InfoUpdate) }, focusApp = r.focusApp)
        }
        composable<Route.InfoUpdate> { UpdateScreen(onBack = back) }

        composable<Route.User> { UserScreen(onBack = back, onAddPet = addPet, onNoPetsLeft = toOnboarding) }
    }
}
