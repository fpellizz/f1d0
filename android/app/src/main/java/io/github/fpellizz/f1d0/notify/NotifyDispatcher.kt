package io.github.fpellizz.f1d0.notify

import android.util.Log
import io.github.fpellizz.f1d0.core.ForwardSettings
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.F1d0Error
import io.github.fpellizz.f1d0.core.model.NotifyEvent
import io.github.fpellizz.f1d0.core.model.NotifyType
import io.github.fpellizz.f1d0.core.model.PetId
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeoutOrNull
import java.time.LocalTime

/**
 * Delivers phone notifications to the target pets: every target in parallel, BLE first then
 * HTTP (the repository routes), retries with backoff until the event expires (§5.4).
 */
class NotifyDispatcher(
    private val repository: PetRepository,
    private val pets: PairedPetStore,
    private val settings: Flow<ForwardSettings>,
    private val scope: CoroutineScope,
    ownPackage: String,
) {
    private val policy = ForwardPolicy(ownPackage)
    private val lock = Mutex()

    fun posted(n: PostedNotification) {
        scope.launch {
            val s = settings.first()
            val ev = lock.withLock { policy.onPosted(n, s, System.currentTimeMillis(), LocalTime.now()) } ?: return@launch
            deliver(ev, s)
        }
    }

    fun removed(pkg: String, key: String, category: String?, label: String?) {
        scope.launch {
            val ev = lock.withLock { policy.onRemoved(pkg, key, category, label) } ?: return@launch
            deliver(ev, settings.first())
        }
    }

    suspend fun targets(s: ForwardSettings): List<PetId> {
        val list = pets.pets.first()
        return if (s.targets.isEmpty()) list.filter { it.notifyEnabled }.map { it.id }
        else list.filter { it.id in s.targets }.map { it.id }
    }

    /** Deliver now (also used by "send a test"); success if at least one pet got it. */
    suspend fun deliver(ev: NotifyEvent, s: ForwardSettings): Result<Unit> = coroutineScope {
        val ids = targets(s)
        if (ids.isEmpty()) return@coroutineScope Result.failure(F1d0Error.Unsupported("no target pets"))
        val results = ids.map { id -> async { withRetry(id, ev) } }.awaitAll()
        results.firstOrNull { it.isSuccess } ?: results.first()
    }

    private suspend fun withRetry(id: PetId, ev: NotifyEvent): Result<Unit> {
        val ttl = if (ev.type == NotifyType.CALL || ev.type == NotifyType.CALL_END) 30_000L else 600_000L
        val backoff = if (ttl == 30_000L) listOf(2_000L, 5_000L, 10_000L) else listOf(2_000L, 10_000L, 60_000L)
        var last: Result<Unit> = Result.failure(F1d0Error.Unreachable())
        withTimeoutOrNull(ttl) {
            for (attempt in 0..backoff.size) {
                last = repository.sendNotification(id, ev)
                if (last.isSuccess) break
                val e = last.exceptionOrNull()
                if (e is F1d0Error.NotAuthorized || e is F1d0Error.UnknownPet || e is F1d0Error.Rejected) break
                if (attempt < backoff.size) delay(backoff[attempt])
            }
        }
        last.onFailure { Log.i(TAG, "notify ${ev.type} to $id failed: ${it.message}") }
        return last
    }

    companion object {
        private const val TAG = "F1d0Notify"
    }
}
