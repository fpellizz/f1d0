package io.github.fpellizz.f1d0.core.model

import kotlinx.serialization.Serializable

/**
 * Identity of a paired F1d0 inside the app.
 *
 * For boards paired through the app QR (`f1d0://p?…&i=<pet_id>`) this is the 8-hex-digit
 * `pet_id` of the board (the same id of the friends beacon, `/api/friends` `id`), lower case.
 * Boards added by address only (old firmware, "http-only" pairing) get `"host:<address>"` until
 * their `pet_id` is known.
 */
@Serializable
@JvmInline
value class PetId(val value: String) {
    override fun toString(): String = value

    companion object {
        fun ofHost(address: String): PetId = PetId("host:${address.lowercase()}")
    }
}

/** 8-hex-digit id of another F1d0 heard over BLE (`/api/friends` `list[].id`). */
@Serializable
@JvmInline
value class FriendId(val hex: String) {
    override fun toString(): String = hex
}
