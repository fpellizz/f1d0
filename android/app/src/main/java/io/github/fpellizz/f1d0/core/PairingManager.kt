package io.github.fpellizz.f1d0.core

import android.content.IntentSender
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.pairing.QrPayload
import kotlinx.coroutines.flow.Flow

/**
 * QR → BLE pairing (protocollo-ble.md §4): companion association, LESC bonding, proof of the QR
 * secret, app token. The flow completes after [PairingStep.Done] or [PairingStep.Failed].
 */
interface PairingManager {
    /**
     * Pair the board of [payload] ([QrPayload.AppPairing]; [QrPayload.WebPage] pairs over HTTP
     * only). Collect it to drive the UI; cancelling the collection cancels the pairing.
     */
    fun pair(payload: QrPayload): Flow<PairingStep>

    /** User confirmed the numeric comparison code on the phone (step [PairingStep.ConfirmCode]). */
    fun confirmCode(accepted: Boolean)

    fun cancel()
}

sealed interface PairingStep {
    /**
     * System "connect to F1d0?" companion dialog (CompanionDeviceManager): the UI must launch
     * [intentSender] (StartIntentSenderForResult). The flow goes on by itself when the user
     * answers; if they decline, pairing continues without background presence.
     */
    data class ApproveCompanion(val intentSender: IntentSender) : PairingStep
    data object Connecting : PairingStep
    /**
     * 6 digits shown on the board too. Android shows its own "Pair?" dialog with the same code
     * (apps cannot confirm it for the user): the UI tells the user to check the code, tap
     * "Pair" in that dialog and press the board button. [PairingManager.confirmCode] with
     * `false` aborts.
     */
    data class ConfirmCode(val code: String) : PairingStep
    /** Bond accepted on the phone, waiting for the button on the board. */
    data object WaitingBoardButton : PairingStep
    /** Proving the QR secret and fetching the app token. */
    data object Authorizing : PairingStep
    data class Done(val petId: PetId) : PairingStep
    data class Failed(val reason: PairingFailure, val detail: String? = null) : PairingStep
}

enum class PairingFailure {
    /** Not a QR the app can pair with (e.g. setup Wi-Fi QR: use the setup flow). */
    INVALID_QR,
    BLUETOOTH_OFF,
    PERMISSION_DENIED,
    /** Board not found / connection lost. */
    NOT_FOUND,
    /** Bonding refused or codes did not match. */
    BOND_FAILED,
    /** QR secret rejected (expired QR: show it again on the board). */
    SECRET_REJECTED,
    /** Board button not pressed in time. */
    TIMEOUT,
    /** User cancelled. */
    CANCELLED,
    /** Board already has the maximum number of phones / busy (OTA). */
    BUSY,
    UNKNOWN,
}
