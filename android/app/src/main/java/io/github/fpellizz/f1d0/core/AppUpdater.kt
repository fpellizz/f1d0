package io.github.fpellizz.f1d0.core

import android.content.Intent
import kotlinx.coroutines.flow.StateFlow

/**
 * Self-update of the app from GitHub releases (tags `app-vX.Y.Z`, asset `f1d0-app-vX.Y.Z.apk`).
 * Firmware tags `vX.Y.Z` are ignored.
 */
interface AppUpdater {
    val state: StateFlow<UpdateState>

    /** Ask GitHub for the newest app release; ends in UpToDate, Available or Error. */
    suspend fun check()

    /**
     * Download the available APK (Downloading → ReadyToInstall) and hand it to the system
     * installer. Ends in NeedsInstallPermission when the user must allow "install unknown apps".
     */
    suspend fun downloadAndInstall()

    /** Intent to the "install unknown apps" settings page of this app. */
    fun installPermissionIntent(): Intent
}

sealed interface UpdateState {
    data object Idle : UpdateState
    data object Checking : UpdateState
    data class UpToDate(val current: String) : UpdateState
    data class Available(val version: String, val notes: String?, val sizeBytes: Long) : UpdateState
    /** [progress] 0f..1f. */
    data class Downloading(val progress: Float) : UpdateState
    /** APK handed to the system installer, waiting for the user's confirmation. */
    data object ReadyToInstall : UpdateState
    /** Use [AppUpdater.installPermissionIntent], then call downloadAndInstall() again. */
    data object NeedsInstallPermission : UpdateState
    data class Error(val message: String) : UpdateState
}
