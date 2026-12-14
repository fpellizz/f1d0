package io.github.fpellizz.f1d0.ble

import io.github.fpellizz.f1d0.core.model.LifeStage
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.MoodDuration
import io.github.fpellizz.f1d0.core.model.MoodMode
import io.github.fpellizz.f1d0.core.model.NotifyEvent
import io.github.fpellizz.f1d0.core.model.PetAction
import io.github.fpellizz.f1d0.core.model.Scene
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json
import java.text.Normalizer
import java.util.Base64
import java.util.UUID
import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

/**
 * Wire format of the app GATT service (docs/app/protocollo-ble.md §2, firmware/main/ble_app.c).
 * Pure Kotlin, unit-tested on the JVM.
 */
object BleProtocol {

    private fun uuid(short: Int) = UUID.fromString("f1d0%04x-6a1b-4c3e-9d2f-5e8b7c6a4d30".format(short))

    val SERVICE_PRESENCE: UUID = uuid(0x0001)
    val SERVICE: UUID = uuid(0x0010)
    val CHR_INFO: UUID = uuid(0x0011)
    val CHR_STATUS: UUID = uuid(0x0012)
    val CHR_CMD: UUID = uuid(0x0013)
    val CHR_NOTIFY: UUID = uuid(0x0014)
    val CHR_AUTH: UUID = uuid(0x0015)
    val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")

    const val FMT_VER = 1
    const val MTU = 247

    /** Application ATT errors (§2.8). */
    const val ERR_UNSUPPORTED = 0x80
    const val ERR_PARAMS = 0x81
    const val ERR_BUSY = 0x82
    const val ERR_NOT_APP = 0x83

    /** Max bytes of sender / app name in `NOTIFY` (firmware NOTIFY_FROM_LEN-1 / NOTIFY_APP_LEN-1). */
    const val FROM_MAX = 23
    const val APP_MAX = 15

    // ---- CMD ----

    fun cmdMood(mood: Mood?, duration: MoodDuration): ByteArray {
        if (mood == null) return bytes(0x01, Mood.PROTOCOL_AUTO)
        val (mode, secs) = when (duration) {
            MoodDuration.TEN_SECONDS -> 1 to 10
            MoodDuration.ONE_MINUTE -> 1 to 60
            MoodDuration.UNTIL_AUTO -> 2 to 0
        }
        return bytes(0x01, mood.protocolId, mode, secs and 0xFF, secs shr 8)
    }

    /** null when the action has no BLE form. */
    fun cmdAction(action: PetAction): ByteArray? = when (action) {
        PetAction.Cuddle -> bytes(0x02, 1)
        PetAction.Play -> bytes(0x02, 2)
        PetAction.Surprise -> bytes(0x02, 3)
        PetAction.ShowStats -> bytes(0x02, 4)
        PetAction.ShowQr -> bytes(0x02, 5)
        is PetAction.PlayScene -> bytes(0x03, action.scene.protocolId)
        PetAction.ShowClock -> bytes(0x04, 8)
        PetAction.Find -> bytes(0x05)
    }

    // ---- NOTIFY ----

    fun notify(event: NotifyEvent, seq: Int): ByteArray {
        val from = ascii(event.from, FROM_MAX)
        val app = ascii(event.app, APP_MAX)
        return byteArrayOf(
            FMT_VER.toByte(), event.type.protocolId.toByte(), (seq and 0xFF).toByte(), ((seq shr 8) and 0xFF).toByte(),
            from.size.toByte(),
        ) + from + byteArrayOf(app.size.toByte()) + app
    }

    /** Display fonts have no accents: è → e, ñ → n, anything else non-printable dropped. */
    fun transliterate(s: String): String {
        val decomposed = Normalizer.normalize(s, Normalizer.Form.NFD)
        val sb = StringBuilder()
        for (c in decomposed) {
            when {
                c.code in 0x20..0x7E -> sb.append(c)
                c == 'ß' -> sb.append("ss")
                c == 'æ' -> sb.append("ae")
                c == 'ø' -> sb.append('o')
                c == 'ł' -> sb.append('l')
                c == '’' || c == '‘' -> sb.append('\'')
                c == '“' || c == '”' -> sb.append('"')
                Character.isWhitespace(c) -> sb.append(' ')
            }
        }
        return sb.toString().replace(Regex(" {2,}"), " ").trim()
    }

    fun ascii(s: String?, max: Int): ByteArray =
        if (s.isNullOrBlank()) ByteArray(0) else transliterate(s).take(max).toByteArray(Charsets.US_ASCII)

    // ---- AUTH ----

    sealed interface AuthState {
        /** Not paired and no QR window: show the QR again. */
        data object NeedsQr : AuthState
        data class Nonce(val nonce: ByteArray) : AuthState
        /** App token, 32 hex lower case. */
        data class Token(val hex: String) : AuthState {
            override fun toString() = "Token(***)"
        }
    }

    fun parseAuth(b: ByteArray): AuthState? {
        if (b.size < 2 || b[0].toInt() != FMT_VER) return null
        return when (b[1].toInt()) {
            0 -> AuthState.NeedsQr
            1 -> if (b.size >= 18) AuthState.Nonce(b.copyOfRange(2, 18)) else null
            2 -> if (b.size >= 18) AuthState.Token(b.copyOfRange(2, 18).toHex()) else null
            else -> null
        }
    }

    /**
     * Proof of the QR secret: HMAC-SHA256(k, "f1d0-pair" | nonce | pet_id as 8 lower-case hex)[0..15].
     * NOTE: protocollo-ble.md §4.4 also mixes in the phone identity address, but Android apps
     * cannot read their own Bluetooth address: the firmware (ble_app.c proof_ok) leaves it out.
     */
    fun proof(secretB64Url: String, nonce: ByteArray, petId: String): ByteArray {
        val k = Base64.getUrlDecoder().decode(secretB64Url.trimEnd('='))
        val mac = Mac.getInstance("HmacSHA256")
        mac.init(SecretKeySpec(k, "HmacSHA256"))
        mac.update("f1d0-pair".toByteArray(Charsets.US_ASCII))
        mac.update(nonce)
        mac.update(petId.lowercase().toByteArray(Charsets.US_ASCII))
        return mac.doFinal().copyOf(16)
    }

    /** `AUTH` write: version, proof, label (phone model, ASCII ≤ 15). */
    fun authWrite(proof: ByteArray, label: String?): ByteArray {
        require(proof.size == 16)
        val l = ascii(label, 15)
        return byteArrayOf(FMT_VER.toByte()) + proof + byteArrayOf(l.size.toByte()) + l
    }

    // ---- INFO ----

    @Serializable
    data class Info(
        val p: String = "1.0",
        val fw: String = "",
        val id: String = "",
        val name: String = "",
        val animal: String = "cat",
        val color: String = "b15cff",
        val host: String = "",
        val ip: String = "",
        val net: Int = 0,
        val apps: Int = 0,
    ) {
        val protocolMajor: Int get() = p.substringBefore('.').toIntOrNull() ?: 1
    }

    private val json = Json { ignoreUnknownKeys = true; isLenient = true; coerceInputValues = true }

    fun parseInfo(b: ByteArray): Info? = runCatching { json.decodeFromString<Info>(String(b, Charsets.UTF_8)) }.getOrNull()

    // ---- STATUS ----

    data class QuickStatus(
        val mood: Mood,
        val moodMode: MoodMode,
        /** Playing scene; null for none or a non-playable one (notifications, ball). */
        val scene: Scene?,
        val energy: Int,
        val affection: Int,
        val play: Int,
        val night: Boolean,
        val napping: Boolean,
        val phoneNear: Boolean,
        val ringing: Boolean,
        val setupAp: Boolean,
        val otaBusy: Boolean,
        val wifiConnected: Boolean,
        val panelOnScreen: Boolean,
        val stage: LifeStage,
        val friendsNear: Int,
        val wifiRssi: Int,
        /** Dotted IPv4, null if none. */
        val ip: String?,
        val diarySeq: Int,
        val statusSeq: Int,
    )

    fun parseStatus(b: ByteArray): QuickStatus? {
        if (b.size < 20 || b[0].toInt() != 1) return null
        fun u(i: Int) = b[i].toInt() and 0xFF
        val flags = u(7)
        val ipBytes = (12..15).map { u(it) }
        return QuickStatus(
            mood = Mood.fromProtocolId(u(1)) ?: Mood.IDLE,
            moodMode = when (u(2)) { 1 -> MoodMode.TIMED; 2 -> MoodMode.UNTIL_AUTO; else -> MoodMode.AUTO },
            scene = Scene.fromProtocolId(u(3)),
            energy = u(4).coerceAtMost(100),
            affection = u(5).coerceAtMost(100),
            play = u(6).coerceAtMost(100),
            night = flags and 0x01 != 0,
            napping = flags and 0x02 != 0,
            phoneNear = flags and 0x04 != 0,
            ringing = flags and 0x08 != 0,
            setupAp = flags and 0x10 != 0,
            otaBusy = flags and 0x20 != 0,
            wifiConnected = flags and 0x40 != 0,
            panelOnScreen = flags and 0x80 != 0,
            stage = when (u(8)) { 0 -> LifeStage.PUPPY; 1 -> LifeStage.YOUNG; else -> LifeStage.ADULT },
            friendsNear = u(9),
            wifiRssi = b[10].toInt(),
            ip = if (ipBytes.all { it == 0 }) null else ipBytes.joinToString("."),
            diarySeq = u(16) or (u(17) shl 8),
            statusSeq = u(18) or (u(19) shl 8),
        )
    }

    // ---- helpers ----

    private fun bytes(vararg v: Int) = ByteArray(v.size) { v[it].toByte() }

    fun ByteArray.toHex(): String = joinToString("") { "%02x".format(it.toInt() and 0xFF) }

    /** `E83DC1D27208` → `E8:3D:C1:D2:72:08` (Android address format). */
    fun macWithColons(hex12: String): String = hex12.uppercase().chunked(2).joinToString(":")
}
