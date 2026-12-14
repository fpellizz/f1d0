package io.github.fpellizz.f1d0.ui.common

import android.content.Context
import io.github.fpellizz.f1d0.R

/**
 * Italian strings produced by the firmware (diary, reset reasons, OTA and Wi-Fi messages,
 * HTTP errors) → English, same table as `DEV`/`DEVRE`/`ERRS` in firmware/main/web/index.html
 * plus the newer diary lines of mind.c. Unknown texts are shown unchanged.
 */
object FirmwareText {

    fun isEnglish(context: Context): Boolean = context.resources.configuration.locales[0].language != "it"

    private val WEATHER = mapOf(
        "sereno" to "clear", "nuvoloso" to "cloudy", "nebbia" to "fog", "pioggia" to "rain", "neve" to "snow", "temporale" to "thunderstorm",
    )

    private val DEV = mapOf(
        "accensione" to "power on", "riavvio software" to "software restart", "crash (panic)" to "crash (panic)", "watchdog" to "watchdog",
        "calo di tensione" to "brownout", "risveglio da deep sleep" to "deep sleep wake-up", "reset USB" to "USB reset", "reset JTAG" to "JTAG reset",
        "reset esterno" to "external reset", "sconosciuto" to "unknown", "aggiornamento OTA" to "OTA update",
        "file non valido" to "invalid file", "firmware per un altro chip" to "firmware for another chip", "non è un firmware di F1d0" to "not an F1d0 firmware",
        "scrittura non riuscita" to "write failed", "file incompleto" to "incomplete file", "file danneggiato o incompleto" to "damaged or incomplete file",
        "installazione non riuscita" to "install failed", "annullato: tasto non premuto" to "cancelled: button not pressed", "annullato dal tasto" to "cancelled with the button",
        "F1d0 si sta ancora avviando, riprova tra poco" to "F1d0 is still starting up, try again shortly",
        "aggiornamento annullato da poco, riprova tra un minuto" to "update cancelled moments ago, try again in a minute",
        "nessuna partizione OTA" to "no OTA partition", "memoria insufficiente" to "out of memory", "GitHub non raggiungibile" to "GitHub not reachable",
        "release non trovata" to "release not found", "download non riuscito" to "download failed", "download interrotto" to "download interrupted",
        "caricamento interrotto" to "upload interrupted", "aggiornamento già in corso" to "update already running", "versione non valida" to "invalid version",
        "aggiornamento non riuscito" to "update failed",
        "rete non trovata (solo 2.4 GHz)" to "network not found (2.4 GHz only)", "password errata?" to "wrong password?", "connessione rifiutata" to "connection refused",
        "segnale perso" to "signal lost", "errore Wi-Fi" to "Wi-Fi error",
        "Mi annoio..." to "I'm bored...", "Mi sento un po' solo" to "I'm feeling a bit lonely", "Mi hai accarezzato" to "You petted me",
        "Abbiamo giocato!" to "We played!", "Sei arrivato!" to "You're here!", "Te ne sei andato" to "You left", "Mi sono svegliato" to "I woke up",
        "Buonanotte" to "Good night", "Ero stanco: pisolino" to "I was tired: nap time", "Non c'era nessuno: mi sono appisolato" to "Nobody was around: I dozed off",
        "Ho inseguito un moscerino" to "I chased a gnat", "Ho fatto una puzzetta" to "I farted", "Oggi compio 1 giorno!" to "I'm 1 day old today!",
        "Sono cresciuto: non sono piu' un cucciolo" to "I've grown: I'm not a baby anymore", "Una settimana insieme!" to "One week together!",
        "Sono diventato adulto!" to "I'm all grown up!", "Un mese insieme!" to "One month together!", "100 giorni insieme!" to "100 days together!",
        "Buon compleanno: un anno insieme!" to "Happy birthday: one year together!",
        "dorme" to "asleep", "password richiesta" to "password required", "rete in uso: collegati prima a un'altra" to "network in use: join another one first",
        "rete non salvata" to "network not saved", "troppi amici" to "too many friends", "amico non qui vicino" to "friend not nearby",
        "F1d0 non piu' nei paraggi" to "that F1d0 is no longer around",
    )

    private val DEVRE: List<Pair<Regex, (MatchResult) -> String>> = listOf(
        Regex("""^Sei tornato! \(via da (\d+) (min|h)\)$""") to { m -> "Welcome back! (away for ${m.groupValues[1]} ${m.groupValues[2]})" },
        Regex("""^Finalmente! Via da (\d+) giorni$""") to { m -> "Finally! Away for ${m.groupValues[1]} days" },
        Regex("""^Il tempo e' cambiato: (.+)$""") to { m -> "The weather changed: " + (WEATHER[m.groupValues[1]] ?: m.groupValues[1]) },
        Regex("""^Traguardo: (\d+) carezze!$""") to { m -> "Milestone: ${m.groupValues[1]} pets!" },
        Regex("""^Traguardo: (\d+) partite insieme!$""") to { m -> "Milestone: ${m.groupValues[1]} games together!" },
        Regex("""^Traguardo: (\d+) moscerini inseguiti$""") to { m -> "Milestone: ${m.groupValues[1]} gnats chased" },
        Regex("""^Ho conosciuto (.+)$""") to { m -> "I met ${m.groupValues[1]}" },
        Regex("""^Ho rivisto (.+)$""") to { m -> "I saw ${m.groupValues[1]} again" },
        Regex("""^Ho giocato a palla con (.+)$""") to { m -> "I played ball with ${m.groupValues[1]}" },
        Regex("""^Ho giocato con (.+)$""") to { m -> "I played with ${m.groupValues[1]}" },
    )

    /** Milestones are highlighted in the pet colour in the diary (ux.md §3.6). */
    private val MILESTONES = setOf(
        "Oggi compio 1 giorno!", "Sono cresciuto: non sono piu' un cucciolo", "Una settimana insieme!", "Sono diventato adulto!",
        "Un mese insieme!", "100 giorni insieme!", "Buon compleanno: un anno insieme!",
    )

    fun isMilestone(text: String): Boolean = text.startsWith("Traguardo") || text in MILESTONES

    fun translate(text: String, english: Boolean): String {
        if (!english) return text
        DEV[text]?.let { return it }
        for ((re, f) in DEVRE) re.matchEntire(text)?.let { return f(it) }
        return text
    }

    /** Firmware HTTP error → message (ERRS of the web page); unknown → the board text itself. */
    fun error(boardMessage: String): UiText {
        val m = boardMessage.lowercase()
        val id = when {
            "password richiesta" in m -> R.string.fw_e_pass
            "rete in uso" in m -> R.string.fw_e_inuse
            "rete non salvata" in m -> R.string.fw_e_notsaved
            "salvataggio non riuscito" in m -> R.string.fw_e_savefail
            "apri la pagina dal telefono" in m -> R.string.fw_e_phone
            "non piu' nei paraggi" in m -> R.string.fw_e_frgone
            "troppi amici" in m -> R.string.fw_e_frmax
            "non qui vicino" in m -> R.string.fw_e_frfar
            m.startsWith("dorme") -> R.string.fw_e_sleep
            "bluetooth non attivo" in m -> R.string.fw_e_noble
            else -> null
        }
        return if (id != null) UiText.of(id) else UiText.Firmware(boardMessage)
    }
}
