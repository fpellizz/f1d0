package io.github.fpellizz.f1d0.ui.info


import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.core.AppUpdater
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.UpdateState
import io.github.fpellizz.f1d0.core.model.FirmwareRelease
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.VersionInfo
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch
import javax.inject.Inject

/** Latest firmware release as seen from the phone (GitHub). */
sealed interface LatestFirmware {
    data object Loading : LatestFirmware
    data object Failed : LatestFirmware
    data class Known(val release: FirmwareRelease) : LatestFirmware
}

/** True when [latest] (`v0.18.0`) is a higher semver than [installed] (`v0.17.1` / `0.17.1-3-gabc`). */
internal fun isNewerVersion(latest: String, installed: String): Boolean {
    fun parse(s: String): List<Int> = Regex("\\d+").findAll(s.trimStart('v', 'V').substringBefore('-')).map { it.value.toInt() }.toList()
    val a = parse(latest)
    val b = parse(installed)
    for (i in 0 until maxOf(a.size, b.size)) {
        val x = a.getOrElse(i) { 0 }
        val y = b.getOrElse(i) { 0 }
        if (x != y) return x > y
    }
    return false
}

@HiltViewModel
class InfoViewModel @Inject constructor(
    store: PairedPetStore,
    repository: PetRepository,
    private val appUpdater: AppUpdater,
) : PetViewModel(store, repository) {

    private val _version = MutableStateFlow<VersionInfo?>(null)
    val version: StateFlow<VersionInfo?> = _version.asStateFlow()

    private val _latest = MutableStateFlow<LatestFirmware>(LatestFirmware.Loading)
    val latest: StateFlow<LatestFirmware> = _latest.asStateFlow()

    val appState: StateFlow<UpdateState> = appUpdater.state

    init {
        viewModelScope.launch {
            pet.map { it?.id }.filterNotNull().distinctUntilChanged().collect { loadVersion(it) }
        }
        viewModelScope.launch { loadLatest() }
    }

    private suspend fun loadVersion(id: PetId) {
        repository.version(id).onSuccess { _version.value = it }
    }

    private suspend fun loadLatest() {
        repository.latestFirmwareRelease()
            .onSuccess { _latest.value = LatestFirmware.Known(it) }
            .onFailure { _latest.value = LatestFirmware.Failed }
    }

    override suspend fun onRefresh(id: PetId) {
        loadVersion(id)
        loadLatest()
    }

    fun checkApp() {
        viewModelScope.launch { appUpdater.check() }
    }

    fun downloadApp() {
        viewModelScope.launch { appUpdater.downloadAndInstall() }
    }

    fun installPermissionIntent() = appUpdater.installPermissionIntent()
}
