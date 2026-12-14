package io.github.fpellizz.f1d0.core.fake

import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetId
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.update

/** In-memory [PairedPetStore], pre-filled with Luna and Figaro (empty = onboarding). */
class FakePairedPetStore(initial: List<PairedPet> = FakeData.pairedPets) : PairedPetStore {

    private val list = MutableStateFlow(initial.sortedBy { it.order })
    private val selected = MutableStateFlow(initial.firstOrNull()?.id)

    override val pets: Flow<List<PairedPet>> = list

    override val selectedPetId: Flow<PetId?> = combine(list, selected) { l, s ->
        s?.takeIf { id -> l.any { it.id == id } } ?: l.firstOrNull()?.id
    }

    override suspend fun select(id: PetId) {
        selected.value = id
    }

    override suspend fun upsert(pet: PairedPet) = list.update { l ->
        if (l.any { it.id == pet.id }) l.map { if (it.id == pet.id) pet else it }
        else l + pet.copy(order = (l.maxOfOrNull { it.order } ?: -1) + 1)
    }

    override suspend fun remove(id: PetId) = list.update { l -> l.filterNot { it.id == id } }

    override suspend fun reorder(ids: List<PetId>) = list.update { l ->
        val first = ids.mapNotNull { id -> l.firstOrNull { it.id == id } }
        (first + (l - first.toSet())).mapIndexed { i, p -> p.copy(order = i) }
    }
}
