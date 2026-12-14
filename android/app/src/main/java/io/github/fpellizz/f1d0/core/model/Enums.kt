package io.github.fpellizz.f1d0.core.model

/**
 * Stable identifiers shared with the firmware.
 *
 * - [Animal.id], [Mood.id], [Scene.actionId], [NotifyType.id]: the strings used by the HTTP API
 *   (`firmware/main/web.c`) and stored in NVS. Never rename them.
 * - `protocolId`: the byte used by the BLE GATT protocol (`docs/app/protocollo-ble.md` §2.7).
 *   TODO: confirm against the tables of `ble_app.c` when the firmware side exists; today they
 *   follow the firmware enum order (`face_mood_t`, `face_scene_t`, `notify_type_t`).
 */

/** The 12 animals the user can choose (`cfg.animal`, `config animal=`). */
enum class Animal(val id: String) {
    CAT("cat"), DOG("dog"), CHICK("chick"), KOALA("koala"), MONKEY("monkey"), BUNNY("bunny"),
    PANDA("panda"), HAMSTER("hamster"), FOX("fox"), BEAR("bear"), PENGUIN("penguin"), PIGLET("piglet");

    companion object {
        val DEFAULT = CAT
        fun fromId(id: String?): Animal = entries.firstOrNull { it.id == id } ?: DEFAULT
    }
}

/**
 * The 9 moods of the face (`face.c` `s_names`, `/api/status` `mood`, `/api/mood mood=`).
 *
 * [artFallback] is the illustration used when `<animal>-<mood>.svg` does not exist yet
 * (`wink` and `suspicious` reuse `happy` / `angry`, see ux.md §3.4); after it the base
 * `<animal>.svg` is used.
 */
enum class Mood(val id: String, val protocolId: Int, val artFallback: Mood? = null) {
    IDLE("idle", 0),
    HAPPY("happy", 1),
    SURPRISED("surprised", 2),
    SLEEPY("sleepy", 3),
    ANGRY("angry", 4),
    SAD("sad", 5),
    WINK("wink", 6, artFallback = HAPPY),
    SUSPICIOUS("suspicious", 7, artFallback = ANGRY),
    LOVE("love", 8);

    companion object {
        /** BLE `CMD MOOD` value meaning "back to auto". */
        const val PROTOCOL_AUTO = 0xFF

        fun fromId(id: String?): Mood = entries.firstOrNull { it.id == id } ?: IDLE
        fun fromProtocolId(id: Int): Mood? = entries.firstOrNull { it.protocolId == id }
    }
}

/** How long a mood forced from the app lasts (`/api/mood ms=`; 0 = until "auto"). */
enum class MoodDuration(val millis: Long) {
    TEN_SECONDS(10_000),
    ONE_MINUTE(60_000),
    UNTIL_AUTO(0),
}

/** Mood mode (BLE `STATUS` byte 2). Over HTTP only "manual or not" is known. */
enum class MoodMode { AUTO, TIMED, UNTIL_AUTO }

/** Groups of scenes in the Animations screen (ux.md §3.5). */
enum class SceneGroup { SLEEPY, FUNNY, CALM, PARTY }

/**
 * The 17 scenes that can be started from the page / app.
 *
 * - [actionId]: value of `POST /api/act action=` (`web.c` `act_post`).
 * - [faceName]: name in `face.c` `s_scene_names` (differs only for `look` / `look_around`).
 * - [protocolId]: BLE id (= `face_scene_t` index today, 0 = none).
 */
enum class Scene(val actionId: String, val faceName: String, val protocolId: Int, val group: SceneGroup) {
    YAWN("yawn", "yawn", 1, SceneGroup.SLEEPY),
    STRETCH("stretch", "stretch", 2, SceneGroup.SLEEPY),
    LOOK_AROUND("look", "look_around", 3, SceneGroup.CALM),
    FLY("fly", "fly", 4, SceneGroup.CALM),
    DOZE("doze", "doze", 5, SceneGroup.SLEEPY),
    DIZZY("dizzy", "dizzy", 6, SceneGroup.FUNNY),
    SNEEZE("sneeze", "sneeze", 7, SceneGroup.FUNNY),
    ROLL("roll", "roll", 8, SceneGroup.FUNNY),
    READ("read", "read", 9, SceneGroup.CALM),
    FART("fart", "fart", 10, SceneGroup.FUNNY),
    CONFETTI("confetti", "confetti", 11, SceneGroup.PARTY),
    HICCUP("hiccup", "hiccup", 12, SceneGroup.FUNNY),
    SHIVER("shiver", "shiver", 13, SceneGroup.FUNNY),
    DRINK("drink", "drink", 14, SceneGroup.CALM),
    CUCKOO("cuckoo", "cuckoo", 15, SceneGroup.PARTY),
    BUBBLE("bubble", "bubble", 16, SceneGroup.CALM),
    PEEK("peek", "peek", 17, SceneGroup.CALM);

    companion object {
        fun fromActionId(id: String?): Scene? = entries.firstOrNull { it.actionId == id }
        fun fromFaceName(name: String?): Scene? = entries.firstOrNull { it.faceName == name }
        fun fromProtocolId(id: Int): Scene? = entries.firstOrNull { it.protocolId == id }
    }
}

/** Life stage (`/api/status` `pet.stage`, Italian on the wire: cucciolo / giovane / adulto). */
enum class LifeStage(val wireIt: String) {
    PUPPY("cucciolo"), YOUNG("giovane"), ADULT("adulto");

    companion object {
        fun fromWire(s: String?): LifeStage = entries.firstOrNull { it.wireIt == s || it.name.equals(s, true) } ?: ADULT
    }
}

/** Weather kind (`/api/status` `weather.label`, Italian on the wire). */
enum class WeatherKind(val wireIt: String) {
    CLEAR("sereno"), CLOUDY("nuvoloso"), FOG("nebbia"), RAIN("pioggia"), SNOW("neve"), STORM("temporale"), UNKNOWN("?");

    companion object {
        fun fromWire(s: String?): WeatherKind = entries.firstOrNull { it.wireIt == s } ?: UNKNOWN
    }
}

/**
 * Sex of the pet (`cfg.sex`, `config sex=m|f|`): only used to agree Italian labels.
 * [UNSET] = not said; Italian texts then use the masculine, as the firmware does.
 */
enum class PetSex(val id: String) {
    UNSET(""), MALE("m"), FEMALE("f");

    companion object {
        fun fromId(id: String?): PetSex = entries.firstOrNull { it.id == id && id.isNotEmpty() } ?: UNSET
    }
}

/** Language of the texts on the board display (`config lang=it|en`). */
enum class DisplayLanguage(val id: String) {
    IT("it"), EN("en");

    companion object {
        fun fromId(id: String?): DisplayLanguage = if (id == "en") EN else IT
    }
}

/** `/api/status` `net.state` (and BLE `INFO.net`). */
enum class NetState(val wire: Int) {
    NO_NETWORK(0), CONNECTED(1), SETUP_AP(2);

    companion object {
        fun fromWire(v: Int): NetState = entries.firstOrNull { it.wire == v } ?: NO_NETWORK
    }
}

/** Where a friend sits relative to the screen (`/api/friends side=<id>:l|r`). */
enum class FriendSide(val wire: String) {
    LEFT("l"), RIGHT("r");

    companion object {
        fun fromWire(s: String?): FriendSide? = entries.firstOrNull { it.wire == s }
    }
}

/** Phone notification kinds (`/api/notify type=`, BLE `NOTIFY` byte 1). */
enum class NotifyType(val id: String, val protocolId: Int) {
    MAIL("mail", 1), MESSAGE("message", 2), CALL("call", 3), CALL_END("call_end", 4),
}

/** `/api/ota` `state`. */
enum class OtaPhase(val wire: String) {
    IDLE("idle"), RECEIVING("receiving"), DOWNLOADING("downloading"), CONFIRM("confirm"),
    INSTALLING("installing"), ERROR("error");

    companion object {
        fun fromWire(s: String?): OtaPhase = entries.firstOrNull { it.wire == s } ?: IDLE
    }
}

/** Transport a value came from (see [io.github.fpellizz.f1d0.core.PetTransport]). */
enum class TransportKind { HTTP, BLE, FAKE }
