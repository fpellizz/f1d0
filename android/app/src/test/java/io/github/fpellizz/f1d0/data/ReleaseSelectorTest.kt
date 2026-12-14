package io.github.fpellizz.f1d0.data

import io.github.fpellizz.f1d0.data.github.GhAsset
import io.github.fpellizz.f1d0.data.github.GhRelease
import io.github.fpellizz.f1d0.data.github.ReleaseSelector
import io.github.fpellizz.f1d0.data.github.SemVer
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ReleaseSelectorTest {

    private fun app(v: String, draft: Boolean = false, pre: Boolean = false, asset: Boolean = true) =
        GhRelease("app-v$v", draft = draft, prerelease = pre, assets = if (asset) listOf(GhAsset("f1d0-app-v$v.apk", 10, "https://github.com/x")) else emptyList())

    private fun fw(v: String) = GhRelease("v$v", assets = listOf(GhAsset("f1d0-v$v-esp32c6-8MB.bin", 1, "")))

    @Test fun semver() {
        assertEquals(SemVer(0, 10, 2), SemVer.parse("v0.10.2"))
        assertEquals(SemVer(0, 1, 0), SemVer.parse("0.1.0-debug"))
        assertNull(SemVer.parse("app-v1.0.0"))
        assertTrue(SemVer(0, 10, 0) > SemVer(0, 9, 9))
    }

    @Test fun latestAppIgnoresFirmwareDraftsPrereleasesAndMissingAssets() {
        val list = listOf(fw("0.99.0"), app("0.2.0"), app("0.10.0"), app("0.11.0", draft = true), app("0.12.0", pre = true), app("0.13.0", asset = false))
        assertEquals("0.10.0", ReleaseSelector.latestApp(list)?.second.toString())
        assertNull(ReleaseSelector.latestApp(listOf(fw("1.0.0"))))
    }

    @Test fun latestFirmwareIgnoresAppTags() {
        assertEquals("v0.18.0", ReleaseSelector.latestFirmware(listOf(app("9.0.0"), fw("0.18.0"), fw("0.9.0")))?.first?.tag)
    }

    @Test fun newer() {
        assertTrue(ReleaseSelector.isNewer(SemVer(0, 2, 0), "0.1.0-debug"))
        assertFalse(ReleaseSelector.isNewer(SemVer(0, 1, 0), "0.1.0"))
        assertFalse(ReleaseSelector.isNewer(SemVer(0, 1, 0), "0.2.0"))
    }
}
