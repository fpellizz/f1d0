package io.github.fpellizz.f1d0.ui.onboarding

import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import javax.inject.Inject

/** The just-paired pet is the selected one ([PetViewModel.pet] / [PetViewModel.petState]). */
@HiltViewModel
class DoneViewModel @Inject constructor(store: PairedPetStore, repository: PetRepository) : PetViewModel(store, repository)
