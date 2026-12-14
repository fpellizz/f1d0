package io.github.fpellizz.f1d0.data.store

import androidx.datastore.core.DataStore
import androidx.datastore.preferences.core.Preferences
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.stringPreferencesKey
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.data.crypto.SecretCipher
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json

/** Persisted form of [PairedPet] (DataStore, JSON). */
@Serializable
internal data class PetRecord(
    val id: String,
    val name: String,
    val animal: String,
    val color: Int,
    val host: String? = null,
    val lastIp: String? = null,
    val bleAddress: String? = null,
    val cdm: Int? = null,
    val notify: Boolean = true,
    val order: Int = 0,
    val added: Long = 0,
) {
    fun toDomain() = PairedPet(
        PetId(id), name, Animal.fromId(animal), color, host, lastIp, bleAddress, cdm, notify, order, added,
    )

    companion object {
        fun of(p: PairedPet) = PetRecord(
            p.id.value, p.name, p.animal.id, p.color, p.host, p.lastIp, p.bleAddress, p.companionAssociationId,
            p.notifyEnabled, p.order, p.addedAtMillis,
        )
    }
}

/** Kinds of secret kept per pet. */
enum class SecretKind(val key: String) {
    /** App token from BLE `AUTH` (32 hex), sent as `X-F1d0-App`. */
    APP_TOKEN("app"),
    /** Legacy `/api/notify` token (`ntf_tok`), only for boards without app pairing. */
    NOTIFY_TOKEN("ntf"),
}

/** Encrypted per-pet secrets. */
interface PetSecrets {
    suspend fun get(id: PetId, kind: SecretKind): String?
    suspend fun put(id: PetId, kind: SecretKind, value: String?)
    suspend fun removeAll(id: PetId)
}

/**
 * [PairedPetStore] + [PetSecrets] on one Preferences DataStore. Pets are a JSON list (a handful
 * of entries: Room would be overkill); secrets are AES-GCM blobs ([SecretCipher]).
 */
class DataStorePetStore(
    private val ds: DataStore<Preferences>,
    private val cipher: SecretCipher,
) : PairedPetStore, PetSecrets {

    private val json = Json { ignoreUnknownKeys = true }
    private val petsKey = stringPreferencesKey("pets")
    private val selectedKey = stringPreferencesKey("selected")

    private fun decode(p: Preferences): List<PairedPet> =
        p[petsKey]?.let { runCatching { json.decodeFromString<List<PetRecord>>(it) }.getOrNull() }
            ?.map { it.toDomain() }?.sortedBy { it.order } ?: emptyList()

    private fun MutablePreferencesWrapper.write(list: List<PairedPet>) {
        prefs[petsKey] = json.encodeToString(list.map { PetRecord.of(it) })
    }

    override val pets: Flow<List<PairedPet>> = ds.data.map(::decode).distinctUntilChanged()

    override val selectedPetId: Flow<PetId?> = ds.data.map { p ->
        val list = decode(p)
        val sel = p[selectedKey]?.let(::PetId)
        sel?.takeIf { id -> list.any { it.id == id } } ?: list.firstOrNull()?.id
    }.distinctUntilChanged()

    suspend fun current(): List<PairedPet> = pets.first()

    suspend fun get(id: PetId): PairedPet? = current().firstOrNull { it.id == id }

    override suspend fun select(id: PetId) {
        ds.edit { it[selectedKey] = id.value }
    }

    override suspend fun upsert(pet: PairedPet) {
        ds.edit { p ->
            val l = decode(p)
            val next = if (l.any { it.id == pet.id }) l.map { if (it.id == pet.id) pet else it }
            else l + pet.copy(order = (l.maxOfOrNull { it.order } ?: -1) + 1)
            MutablePreferencesWrapper(p).write(next)
        }
    }

    /** Atomic read-modify-write of one pet (no-op if unknown). */
    suspend fun update(id: PetId, transform: (PairedPet) -> PairedPet) {
        ds.edit { p ->
            val l = decode(p)
            if (l.none { it.id == id }) return@edit
            val next = l.map { if (it.id == id) transform(it) else it }
            if (next != l) MutablePreferencesWrapper(p).write(next)
        }
    }

    override suspend fun remove(id: PetId) {
        ds.edit { p ->
            MutablePreferencesWrapper(p).write(decode(p).filterNot { it.id == id })
            SecretKind.entries.forEach { k -> p.remove(secretKey(id, k)) }
            if (p[selectedKey] == id.value) p.remove(selectedKey)
        }
    }

    override suspend fun reorder(ids: List<PetId>) {
        ds.edit { p ->
            val l = decode(p)
            val first = ids.mapNotNull { id -> l.firstOrNull { it.id == id } }
            MutablePreferencesWrapper(p).write((first + (l - first.toSet())).mapIndexed { i, x -> x.copy(order = i) })
        }
    }

    // ---- secrets ----

    private fun secretKey(id: PetId, kind: SecretKind) = stringPreferencesKey("secret.${kind.key}.${id.value}")
    private fun aad(id: PetId, kind: SecretKind) = "f1d0|${kind.key}|${id.value}"

    override suspend fun get(id: PetId, kind: SecretKind): String? =
        ds.data.first()[secretKey(id, kind)]?.let { cipher.decrypt(it, aad(id, kind)) }

    override suspend fun put(id: PetId, kind: SecretKind, value: String?) {
        val blob = value?.let { cipher.encrypt(it, aad(id, kind)) }
        ds.edit { if (blob == null) it.remove(secretKey(id, kind)) else it[secretKey(id, kind)] = blob }
    }

    override suspend fun removeAll(id: PetId) {
        ds.edit { p -> SecretKind.entries.forEach { p.remove(secretKey(id, it)) } }
    }

    /** Re-key a pet (an HTTP-only pet `host:…` learns its real pet id). Secrets are re-encrypted. */
    suspend fun rename(from: PetId, to: PetId) {
        if (from == to) return
        val secrets = SecretKind.entries.associateWith { get(from, it) }
        ds.edit { p ->
            val l = decode(p)
            val old = l.firstOrNull { it.id == from } ?: return@edit
            val rest = l.filterNot { it.id == from || it.id == to }
            MutablePreferencesWrapper(p).write((rest + old.copy(id = to)).sortedBy { it.order })
            if (p[selectedKey] == from.value) p[selectedKey] = to.value
            SecretKind.entries.forEach { p.remove(secretKey(from, it)) }
        }
        secrets.forEach { (k, v) -> if (v != null) put(to, k, v) }
    }
}

/** Tiny helper so list writes share one code path inside `edit {}`. */
@JvmInline
internal value class MutablePreferencesWrapper(val prefs: androidx.datastore.preferences.core.MutablePreferences)
