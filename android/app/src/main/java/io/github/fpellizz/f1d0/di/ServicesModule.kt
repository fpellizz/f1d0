package io.github.fpellizz.f1d0.di

import android.content.Context
import androidx.datastore.core.DataStore
import androidx.datastore.preferences.core.PreferenceDataStoreFactory
import androidx.datastore.preferences.core.Preferences
import androidx.datastore.preferences.preferencesDataStoreFile
import dagger.Module
import dagger.Provides
import dagger.hilt.InstallIn
import dagger.hilt.android.qualifiers.ApplicationContext
import dagger.hilt.components.SingletonComponent
import io.github.fpellizz.f1d0.ble.BleManager
import io.github.fpellizz.f1d0.ble.BlePairingManager
import io.github.fpellizz.f1d0.ble.BleProtocol
import io.github.fpellizz.f1d0.ble.CompanionHelper
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.data.RealPetRepository
import io.github.fpellizz.f1d0.data.crypto.KeystoreSecretCipher
import io.github.fpellizz.f1d0.data.discovery.PetDiscovery
import io.github.fpellizz.f1d0.data.github.GitHubReleases
import io.github.fpellizz.f1d0.data.http.BoardHttp
import io.github.fpellizz.f1d0.data.store.DataStorePetStore
import io.github.fpellizz.f1d0.notify.ForwardSettingsStore
import io.github.fpellizz.f1d0.notify.NotificationForwardingImpl
import io.github.fpellizz.f1d0.notify.NotifyDispatcher
import io.github.fpellizz.f1d0.update.AppUpdaterImpl
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import okhttp3.OkHttpClient
import javax.inject.Qualifier
import javax.inject.Singleton

@Qualifier
@Retention(AnnotationRetention.BINARY)
annotation class AppScope

@Qualifier
@Retention(AnnotationRetention.BINARY)
annotation class PetsData

@Qualifier
@Retention(AnnotationRetention.BINARY)
annotation class NotifyData

/** Data and services layer (HTTP, BLE, persistence, notifications, self-update). */
@Module
@InstallIn(SingletonComponent::class)
object ServicesModule {

    @Provides
    @Singleton
    @AppScope
    fun appScope(): CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.Default)

    @Provides
    @Singleton
    fun okHttp(): OkHttpClient = OkHttpClient.Builder()
        .addInterceptor { chain ->
            chain.proceed(chain.request().newBuilder().header("User-Agent", "F1d0-Android").build())
        }
        .build()

    @Provides
    @Singleton
    fun boardHttp(ok: OkHttpClient) = BoardHttp(ok)

    @Provides
    @Singleton
    fun github(ok: OkHttpClient) = GitHubReleases(ok)

    @Provides
    @Singleton
    @PetsData
    fun petsDataStore(@ApplicationContext ctx: Context): DataStore<Preferences> =
        PreferenceDataStoreFactory.create { ctx.preferencesDataStoreFile("pets") }

    @Provides
    @Singleton
    @NotifyData
    fun notifyDataStore(@ApplicationContext ctx: Context): DataStore<Preferences> =
        PreferenceDataStoreFactory.create { ctx.preferencesDataStoreFile("notify") }

    @Provides
    @Singleton
    fun petStore(@PetsData ds: DataStore<Preferences>) = DataStorePetStore(ds, KeystoreSecretCipher())

    @Provides
    @Singleton
    fun discovery(@ApplicationContext ctx: Context, @AppScope scope: CoroutineScope) = PetDiscovery(ctx, scope)

    @Provides
    @Singleton
    fun bleManager(@ApplicationContext ctx: Context, @AppScope scope: CoroutineScope) = BleManager(ctx, scope)

    @Provides
    @Singleton
    fun companion(@ApplicationContext ctx: Context) = CompanionHelper(ctx)

    @Provides
    @Singleton
    fun realRepository(
        store: DataStorePetStore,
        http: BoardHttp,
        discovery: PetDiscovery,
        ble: BleManager,
        github: GitHubReleases,
        companion: CompanionHelper,
        @AppScope scope: CoroutineScope,
    ) = RealPetRepository(store, http, discovery, ble, github, scope) { pet ->
        companion.disassociate(pet.companionAssociationId, pet.bleAddress?.let(BleProtocol::macWithColons))
    }

    @Provides
    @Singleton
    fun pairing(
        @ApplicationContext ctx: Context,
        ble: BleManager,
        companion: CompanionHelper,
        store: DataStorePetStore,
        repo: RealPetRepository,
    ) = BlePairingManager(ctx, ble, companion, store, repo)

    @Provides
    @Singleton
    fun forwardStore(@NotifyData ds: DataStore<Preferences>) = ForwardSettingsStore(ds)

    @Provides
    @Singleton
    fun dispatcher(
        @ApplicationContext ctx: Context,
        repo: PetRepository,
        pets: PairedPetStore,
        settings: ForwardSettingsStore,
        @AppScope scope: CoroutineScope,
    ) = NotifyDispatcher(repo, pets, settings.settings, scope, ctx.packageName)

    @Provides
    @Singleton
    fun forwarding(@ApplicationContext ctx: Context, store: ForwardSettingsStore, dispatcher: NotifyDispatcher) =
        NotificationForwardingImpl(ctx, store, dispatcher)

    @Provides
    @Singleton
    fun updater(@ApplicationContext ctx: Context, github: GitHubReleases, ok: OkHttpClient) = AppUpdaterImpl(ctx, github, ok)
}
