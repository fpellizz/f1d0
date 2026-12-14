package io.github.fpellizz.f1d0.ui.info

import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.FirmwareImage
import io.github.fpellizz.f1d0.core.model.OtaState
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.VersionInfo
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch
import javax.inject.Inject

@OptIn(ExperimentalCoroutinesApi::class)
@HiltViewModel
class UpdateViewModel @Inject constructor(
    store: PairedPetStore,
    repository: PetRepository,
) : PetViewModel(store, repository) {

    private val _version = MutableStateFlow<VersionInfo?>(null)
    val version: StateFlow<VersionInfo?> = _version.asStateFlow()

    private val _latest = MutableStateFlow<LatestFirmware>(LatestFirmware.Loading)
    val latest: StateFlow<LatestFirmware> = _latest.asStateFlow()

    /** OTA state polled by the repository while this screen is collected. */
    val ota: StateFlow<OtaState?> = pet.flatMapLatest { p -> p?.let { repository.otaState(it.id) } ?: flowOf(null) }
        .stateIn(viewModelScope, SharingStarted.WhileSubscribed(5_000), null)

    /** 0f..1f while the phone is sending a file, null otherwise. */
    private val _uploadProgress = MutableStateFlow<Float?>(null)
    val uploadProgress: StateFlow<Float?> = _uploadProgress.asStateFlow()

    init {
        viewModelScope.launch {
            pet.map { it?.id }.filterNotNull().distinctUntilChanged().collect { loadVersion(it) }
        }
        checkLatest()
    }

    private suspend fun loadVersion(id: PetId) {
        repository.version(id).onSuccess { _version.value = it }
    }

    fun checkLatest() {
        viewModelScope.launch {
            _latest.value = LatestFirmware.Loading
            repository.latestFirmwareRelease()
                .onSuccess { _latest.value = LatestFirmware.Known(it) }
                .onFailure { _latest.value = LatestFirmware.Failed }
        }
    }

    override suspend fun onRefresh(id: PetId) {
        loadVersion(id)
    }

    fun installFromGitHub(tag: String) = op<OtaState>(key = "github") { id -> repository.installFirmwareFromGitHub(id, tag) }

    fun upload(image: FirmwareImage) = op<OtaState>(key = "upload") { id ->
        _uploadProgress.value = 0f
        try {
            repository.uploadFirmware(id, image) { _uploadProgress.value = it }
        } finally {
            _uploadProgress.value = null
        }
    }
}
