package io.github.fpellizz.f1d0.core

import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetId
import kotlinx.coroutines.flow.Flow

/**
 * The pets paired with this phone and the one currently selected (app-side data, never on the
 * board). Secrets (app token, notify token) are stored by the data layer, not exposed here.
 */
interface PairedPetStore {
    /** Paired pets sorted by [PairedPet.order]. */
    val pets: Flow<List<PairedPet>>

    /** Selected pet; falls back to the first paired one, null when none (→ onboarding). */
    val selectedPetId: Flow<PetId?>

    suspend fun select(id: PetId)

    /** Insert or update (matched by [PairedPet.id]). */
    suspend fun upsert(pet: PairedPet)

    suspend fun remove(id: PetId)

    /** New order: ids not listed keep their relative order after the listed ones. */
    suspend fun reorder(ids: List<PetId>)
}
