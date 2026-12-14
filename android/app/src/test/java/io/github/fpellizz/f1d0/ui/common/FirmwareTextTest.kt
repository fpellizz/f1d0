package io.github.fpellizz.f1d0.ui.common

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class FirmwareTextTest {
    @Test fun exactEntriesAreTranslated() {
        assertEquals("You petted me", FirmwareText.translate("Mi hai accarezzato", true))
        assertEquals("I'm 1 day old today!", FirmwareText.translate("Oggi compio 1 giorno!", true))
        assertEquals("brownout", FirmwareText.translate("calo di tensione", true))
    }

    @Test fun patternEntriesKeepNumbersAndNames() {
        assertEquals("Welcome back! (away for 5 h)", FirmwareText.translate("Sei tornato! (via da 5 h)", true))
        assertEquals("Milestone: 100 pets!", FirmwareText.translate("Traguardo: 100 carezze!", true))
        assertEquals("I played with Luna", FirmwareText.translate("Ho giocato con Luna", true))
        assertEquals("I played ball with Luna", FirmwareText.translate("Ho giocato a palla con Luna", true))
        assertEquals("I met Luna", FirmwareText.translate("Ho conosciuto Luna", true))
        assertEquals("The weather changed: rain", FirmwareText.translate("Il tempo e' cambiato: pioggia", true))
    }

    @Test fun italianAndUnknownTextsPassThrough() {
        assertEquals("Mi hai accarezzato", FirmwareText.translate("Mi hai accarezzato", false))
        assertEquals("Testo mai visto", FirmwareText.translate("Testo mai visto", true))
    }

    @Test fun milestonesAreRecognised() {
        assertTrue(FirmwareText.isMilestone("Traguardo: 10 carezze!"))
        assertTrue(FirmwareText.isMilestone("Una settimana insieme!"))
    }
}
