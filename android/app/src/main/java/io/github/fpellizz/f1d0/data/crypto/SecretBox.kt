package io.github.fpellizz.f1d0.data.crypto

import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

/** Encrypts small secrets (app tokens) before they reach DataStore. */
interface SecretCipher {
    fun encrypt(plain: String, aad: String): String
    /** null if the blob cannot be decrypted (key lost after a restore, tampering). */
    fun decrypt(blob: String, aad: String): String?
}

/**
 * AES-256-GCM with a non-exportable key in the Android Keystore (architettura-android.md §2.1;
 * EncryptedSharedPreferences is deprecated). Blob = base64(iv 12 B | ciphertext+tag).
 * [aad] binds a blob to its slot (pet id + kind) so blobs cannot be swapped.
 */
class KeystoreSecretCipher(private val alias: String = "f1d0.secrets.v1") : SecretCipher {

    private fun key(): SecretKey {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (ks.getEntry(alias, null) as? KeyStore.SecretKeyEntry)?.let { return it.secretKey }
        val gen = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore")
        gen.init(
            KeyGenParameterSpec.Builder(alias, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build(),
        )
        return gen.generateKey()
    }

    @Synchronized
    override fun encrypt(plain: String, aad: String): String {
        val c = Cipher.getInstance("AES/GCM/NoPadding")
        c.init(Cipher.ENCRYPT_MODE, key())
        c.updateAAD(aad.toByteArray())
        val ct = c.doFinal(plain.toByteArray())
        return Base64.encodeToString(c.iv + ct, Base64.NO_WRAP)
    }

    @Synchronized
    override fun decrypt(blob: String, aad: String): String? = runCatching {
        val raw = Base64.decode(blob, Base64.NO_WRAP)
        val c = Cipher.getInstance("AES/GCM/NoPadding")
        c.init(Cipher.DECRYPT_MODE, key(), GCMParameterSpec(128, raw, 0, 12))
        c.updateAAD(aad.toByteArray())
        String(c.doFinal(raw, 12, raw.size - 12))
    }.getOrNull()
}
