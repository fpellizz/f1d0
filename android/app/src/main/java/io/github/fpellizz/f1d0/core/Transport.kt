package io.github.fpellizz.f1d0.core

import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.MoodDuration
import io.github.fpellizz.f1d0.core.model.NotifyEvent
import io.github.fpellizz.f1d0.core.model.PetAction
import io.github.fpellizz.f1d0.core.model.PetStatus
import io.github.fpellizz.f1d0.core.model.TransportKind
import kotlinx.coroutines.flow.StateFlow

/** What a transport can do for a given board (depends on transport and firmware version). */
enum class Capability {
    /** Full status (`/api/status`). */
    STATUS,
    /** Compact live status pushed by the board (BLE `STATUS` notify). */
    QUICK_STATUS,
    ACT,
    MOOD,
    NOTIFY,
    FIND,
    CONFIG,
    WIFI_SCAN,
    NETWORKS,
    DIARY,
    FRIENDS,
    OTA_UPLOAD,
    OTA_GITHUB,
    PHONE_WIFI,
    BLE_PAIR,
}

enum class Availability { UNKNOWN, AVAILABLE, UNREACHABLE }

/**
 * One way to talk to ONE board (architettura-android.md §3.2). The repository holds one
 * HTTP and (optionally) one BLE transport per paired pet and routes by [capabilities]:
 *
 * | Operation                         | First | Fallback |
 * |-----------------------------------|-------|----------|
 * | notify                            | BLE   | HTTP     |
 * | quick status                      | BLE   | HTTP     |
 * | act / mood                        | HTTP  | BLE      |
 * | config, networks, friends, diary, | HTTP  | —        |
 * | version, OTA                      |       |          |
 *
 * Only the operations shared by both transports are here; HTTP-only operations live on the
 * HTTP client of the data layer.
 */
interface PetTransport {
    val kind: TransportKind
    val capabilities: StateFlow<Set<Capability>>
    val availability: StateFlow<Availability>

    suspend fun status(): Result<PetStatus>
    suspend fun perform(action: PetAction): Result<Unit>
    suspend fun setMood(mood: Mood?, duration: MoodDuration): Result<Unit>
    suspend fun notify(event: NotifyEvent): Result<Unit>

    /** Release sockets / GATT connection. */
    suspend fun close()
}
