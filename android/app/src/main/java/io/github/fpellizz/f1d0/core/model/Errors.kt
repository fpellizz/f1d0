package io.github.fpellizz.f1d0.core.model

/**
 * Errors returned (inside `Result.failure`) by [io.github.fpellizz.f1d0.core.PetRepository].
 * UI maps them to friendly messages (ux.md §4).
 */
sealed class F1d0Error(message: String? = null, cause: Throwable? = null) : Exception(message, cause) {
    /** No transport could reach the board (timeout, DNS, BLE not connected). */
    class Unreachable(cause: Throwable? = null) : F1d0Error("unreachable", cause)

    /** The board answered with an error status; [boardMessage] is its (Italian) text. */
    class Rejected(val httpCode: Int, val boardMessage: String) : F1d0Error("$httpCode $boardMessage")

    /** The pet is asleep and the action needs it awake (e.g. ball: "dorme"). */
    class Asleep : F1d0Error("asleep")

    /** OTA in progress, setup mode, pairing… (BLE ATT 0x82). */
    class Busy(detail: String? = null) : F1d0Error(detail ?: "busy")

    /** The board (firmware version) or the current transport cannot do this. */
    class Unsupported(val what: String) : F1d0Error("unsupported: $what")

    /** The app is not authorized (BLE ATT 0x83 / 0x05 / 0x0F, HTTP 403): pair again. */
    class NotAuthorized(detail: String? = null) : F1d0Error(detail ?: "not authorized")

    /** Invalid input caught before sending (e.g. non-ASCII name). */
    class InvalidInput(val field: String, detail: String) : F1d0Error("$field: $detail")

    /** Unknown pet id. */
    class UnknownPet(val id: PetId) : F1d0Error("unknown pet $id")
}
