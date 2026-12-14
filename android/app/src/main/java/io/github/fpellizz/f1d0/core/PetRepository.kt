package io.github.fpellizz.f1d0.core

import io.github.fpellizz.f1d0.core.model.ConfigUpdate
import io.github.fpellizz.f1d0.core.model.DiaryEntry
import io.github.fpellizz.f1d0.core.model.FirmwareImage
import io.github.fpellizz.f1d0.core.model.FirmwareRelease
import io.github.fpellizz.f1d0.core.model.FriendId
import io.github.fpellizz.f1d0.core.model.FriendSide
import io.github.fpellizz.f1d0.core.model.FriendsInfo
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.MoodDuration
import io.github.fpellizz.f1d0.core.model.NotificationCounters
import io.github.fpellizz.f1d0.core.model.NotifyEvent
import io.github.fpellizz.f1d0.core.model.OtaState
import io.github.fpellizz.f1d0.core.model.PetAction
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.PetProbe
import io.github.fpellizz.f1d0.core.model.PetState
import io.github.fpellizz.f1d0.core.model.PetStatus
import io.github.fpellizz.f1d0.core.model.SavedNetworks
import io.github.fpellizz.f1d0.core.model.VersionInfo
import io.github.fpellizz.f1d0.core.model.WifiJoinResult
import io.github.fpellizz.f1d0.core.model.WifiNetwork
import kotlinx.coroutines.flow.Flow

/**
 * Everything the UI can ask of a board. One method per function of the web page
 * (architettura-android.md §7.3); the implementation picks the transport (BLE / HTTP, §3.2).
 *
 * Conventions:
 * - every suspend function returns `Result`; failures carry an [io.github.fpellizz.f1d0.core.model.F1d0Error];
 * - functions are main-safe (implementations switch dispatcher themselves);
 * - at most one HTTP request per board at a time (the board has 4 sockets and a weather gate):
 *   callers do not need to serialize, the implementation does.
 */
interface PetRepository {

    // ---- live state ----

    /**
     * Last known state of [petId], refreshed while collected (every ~5 s over HTTP, on change over
     * BLE). Emits immediately with the cached value (or `status = null`).
     */
    fun state(petId: PetId): Flow<PetState>

    /** Force a refresh now (pull-to-refresh). */
    suspend fun refresh(petId: PetId): Result<PetStatus>

    // ---- play / cuddles / scenes / moods ----

    suspend fun perform(petId: PetId, action: PetAction): Result<Unit>

    /** Force [mood] for [duration]; `mood = null` = back to auto (`/api/mood mood=auto`). */
    suspend fun setMood(petId: PetId, mood: Mood?, duration: MoodDuration = MoodDuration.TEN_SECONDS): Result<Unit>

    // ---- memories ----

    /** Diary, newest first (24 entries max). */
    suspend fun diary(petId: PetId): Result<List<DiaryEntry>>

    // ---- settings ----

    suspend fun updateConfig(petId: PetId, update: ConfigUpdate): Result<Unit>

    /**
     * Join a Wi-Fi network. `password = null` with `open = false` = use the password already
     * saved on the board for that SSID. The board restarts when the network changes.
     */
    suspend fun joinWifi(petId: PetId, ssid: String, password: String?, open: Boolean = false): Result<WifiJoinResult>

    /** Scan from the board (slow: up to ~5 s). */
    suspend fun scanWifi(petId: PetId): Result<List<WifiNetwork>>

    suspend fun savedNetworks(petId: PetId): Result<SavedNetworks>

    /** Forget a saved network; the one in use cannot be forgotten (`Rejected`). */
    suspend fun forgetNetwork(petId: PetId, ssid: String): Result<Unit>

    // ---- friends ----

    suspend fun friends(petId: PetId): Result<FriendsInfo>
    suspend fun addFriend(petId: PetId, friend: FriendId): Result<Unit>
    suspend fun removeFriend(petId: PetId, friend: FriendId): Result<Unit>
    suspend fun setFriendSide(petId: PetId, friend: FriendId, side: FriendSide): Result<Unit>

    /** Throw the ball to a friend nearby (`F1d0Error.Asleep` if sleeping). */
    suspend fun throwBall(petId: PetId, friend: FriendId): Result<Unit>

    // ---- this phone ----

    /** Open the 2-minute BLE bonding window (legacy nRF Connect flow; QR pairing replaces it). */
    suspend fun openBlePairingWindow(petId: PetId): Result<Unit>

    /** Forget every bonded phone on the board. */
    suspend fun forgetBlePhones(petId: PetId): Result<Unit>

    /** "This is my phone": the board remembers the IP/MAC of this phone on the home Wi-Fi. */
    suspend fun registerThisPhoneOnWifi(petId: PetId): Result<Unit>
    suspend fun forgetPhoneOnWifi(petId: PetId): Result<Unit>

    // ---- notifications ----

    suspend fun notificationCounters(petId: PetId): Result<NotificationCounters>

    /** Forward a phone notification (BLE `NOTIFY` if connected, else `/api/notify` with token). */
    suspend fun sendNotification(petId: PetId, event: NotifyEvent): Result<Unit>

    /** Rotate / remove the `/api/notify` token (the app stores it, never shows it). */
    suspend fun renewNotifyToken(petId: PetId): Result<Unit>
    suspend fun clearNotifyToken(petId: PetId): Result<Unit>

    // ---- info / update ----

    suspend fun version(petId: PetId): Result<VersionInfo>

    /** OTA state, polled every second while collected. */
    fun otaState(petId: PetId): Flow<OtaState>

    /** Upload an image picked by the user; [onProgress] gets 0f..1f. Ends in `CONFIRM` on success. */
    suspend fun uploadFirmware(petId: PetId, image: FirmwareImage, onProgress: (Float) -> Unit = {}): Result<OtaState>

    /** Ask the board to download release [tag] (`vX.Y.Z`) from GitHub. */
    suspend fun installFirmwareFromGitHub(petId: PetId, tag: String): Result<OtaState>

    /** Latest firmware release (`api.github.com`, called by the phone; tags `vX.Y.Z` only). */
    suspend fun latestFirmwareRelease(): Result<FirmwareRelease>

    // ---- onboarding ----

    /** Talk to a board by address (`luna.local`, an IP, `192.168.4.1`) before pairing it. */
    suspend fun probe(address: String): Result<PetProbe>
}
