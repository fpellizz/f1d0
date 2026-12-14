package io.github.fpellizz.f1d0.di

import dagger.Module
import dagger.Provides
import dagger.hilt.InstallIn
import dagger.hilt.components.SingletonComponent
import io.github.fpellizz.f1d0.BuildConfig
import io.github.fpellizz.f1d0.ble.BlePairingManager
import io.github.fpellizz.f1d0.core.AppUpdater
import io.github.fpellizz.f1d0.core.NotificationForwarding
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PairingManager
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.fake.FakeAppUpdater
import io.github.fpellizz.f1d0.core.fake.FakeNotificationForwarding
import io.github.fpellizz.f1d0.core.fake.FakePairedPetStore
import io.github.fpellizz.f1d0.core.fake.FakePairingManager
import io.github.fpellizz.f1d0.core.fake.FakePetRepository
import io.github.fpellizz.f1d0.data.RealPetRepository
import io.github.fpellizz.f1d0.data.store.DataStorePetStore
import io.github.fpellizz.f1d0.notify.NotificationForwardingImpl
import io.github.fpellizz.f1d0.update.AppUpdaterImpl
import javax.inject.Provider
import javax.inject.Singleton

/**
 * Bindings of the core contract. Real HTTP/BLE implementations by default; the fakes (Luna and
 * Figaro, no board needed) when the build sets USE_FAKE_REPOSITORY (`-Pf1d0.fake=true`).
 * Providers keep the unused side from being created at all.
 */
@Module
@InstallIn(SingletonComponent::class)
object CoreModule {

    private val fake get() = BuildConfig.USE_FAKE_REPOSITORY

    @Provides
    @Singleton
    fun fakePetRepository(): FakePetRepository = FakePetRepository()

    @Provides
    @Singleton
    fun petRepository(fakeRepo: Provider<FakePetRepository>, real: Provider<RealPetRepository>): PetRepository =
        if (fake) fakeRepo.get() else real.get()

    @Provides
    @Singleton
    fun pairedPetStore(real: Provider<DataStorePetStore>): PairedPetStore =
        if (fake) FakePairedPetStore() else real.get()

    @Provides
    @Singleton
    fun appUpdater(real: Provider<AppUpdaterImpl>): AppUpdater = if (fake) FakeAppUpdater() else real.get()

    @Provides
    @Singleton
    fun pairingManager(real: Provider<BlePairingManager>): PairingManager = if (fake) FakePairingManager() else real.get()

    @Provides
    @Singleton
    fun notificationForwarding(real: Provider<NotificationForwardingImpl>): NotificationForwarding =
        if (fake) FakeNotificationForwarding() else real.get()
}
