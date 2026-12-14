package io.github.fpellizz.f1d0

import android.content.Context
import dagger.hilt.android.qualifiers.ApplicationContext
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.update.UpdateCheckWorker
import javax.inject.Inject
import javax.inject.Provider
import javax.inject.Singleton

/** Started from [F1d0App]: creates the repository (persistent BLE links) and schedules the daily update check. */
@Singleton
class ServicesStartup @Inject constructor(
    @ApplicationContext private val context: Context,
    private val repository: Provider<PetRepository>,
) {
    fun start() {
        repository.get()
        runCatching { UpdateCheckWorker.schedule(context) }
    }
}
