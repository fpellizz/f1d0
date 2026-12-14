package io.github.fpellizz.f1d0.core.model

/**
 * One-shot things the user asks the pet to do. Mapping to the transports:
 *
 * | Action        | HTTP                          | BLE `CMD`          |
 * |---------------|-------------------------------|--------------------|
 * | [Cuddle]      | `/api/act action=pet`         | `02 01`            |
 * | [Play]        | `/api/act action=play`        | `02 02`            |
 * | [Surprise]    | `/api/act action=random`      | `02 03`            |
 * | [ShowStats]   | `/api/act action=stats`       | `02 04`            |
 * | [ShowQr]      | `/api/act action=qr`          | `02 05`            |
 * | [PlayScene]   | `/api/act action=<scene>`     | `03 <scene>`       |
 * | [ShowClock]   | `/api/info`                   | `04 <secs>`        |
 * | [Find]        | — (BLE only)                  | `05`               |
 */
sealed interface PetAction {
    /** Short press: love eyes + rainbow. */
    data object Cuddle : PetAction

    /** Double press: play. */
    data object Play : PetAction

    /** Triple press: a random scene, never the same twice in a row. */
    data object Surprise : PetAction

    /** Pet card on the display (5 s hold). */
    data object ShowStats : PetAction

    /** QR codes on the display (10 s hold). */
    data object ShowQr : PetAction

    /** Clock and weather on the display for 8 s. */
    data object ShowClock : PetAction

    data class PlayScene(val scene: Scene) : PetAction

    /** "Where are you?": surprised face + blinking LED (BLE only, new firmware). */
    data object Find : PetAction

    /** Wire value of `/api/act action=`, null when the action is not an `/api/act` call. */
    val httpActionId: String?
        get() = when (this) {
            Cuddle -> "pet"
            Play -> "play"
            Surprise -> "random"
            ShowStats -> "stats"
            ShowQr -> "qr"
            is PlayScene -> scene.actionId
            ShowClock, Find -> null
        }
}
