package io.github.fpellizz.f1d0.ui.navigation

import kotlinx.serialization.Serializable

/**
 * Type-safe routes (Navigation Compose). One per screen of ux.md §2–3.
 * Screens work on the SELECTED pet (PairedPetStore.selectedPetId), so routes carry no pet id;
 * onboarding routes carry what the previous step found.
 */
sealed interface Route {
    // ---- onboarding (ux.md §3.1) ----
    @Serializable data object OnboardingGraph : Route
    @Serializable data object Welcome : Route
    @Serializable data object ScanQr : Route
    @Serializable data object ManualAddress : Route

    /** A board answered at [address] ("Trovato «Luna»"); [pairingUri] = full `f1d0://` QR if scanned. */
    @Serializable data class Found(val address: String, val pairingUri: String? = null) : Route

    /** Setup AP of a new board (`WIFI:` QR): choose the home network. */
    @Serializable data class SetupWifi(val setupSsid: String) : Route
    @Serializable data object Permissions : Route
    @Serializable data object Done : Route

    // ---- main ----
    @Serializable data object Dashboard : Route
    @Serializable data object Cuddle : Route
    @Serializable data object Moods : Route
    @Serializable data object Scenes : Route
    @Serializable data object Memories : Route

    // ---- settings of the selected F1d0 (ux.md §3.7) ----
    @Serializable data object Settings : Route
    @Serializable data object SettingsNight : Route
    @Serializable data object SettingsPlace : Route
    @Serializable data object SettingsLanguage : Route
    @Serializable data object SettingsWifi : Route
    @Serializable data object SettingsFriends : Route

    // ---- info (ux.md §3.8) ----
    /** [focusApp]: scroll to the app-update section (daily update check notification). */
    @Serializable data class Info(val focusApp: Boolean = false) : Route
    @Serializable data object InfoUpdate : Route

    // ---- this phone / user (ux.md §3.9) ----
    @Serializable data object User : Route
}
