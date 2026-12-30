package org.qembian.hosted

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class UpdateCheckTest {
    @Test fun acceptsOptionalVPrefix() {
        val plain = Versions.parse("0.1.0")!!
        val prefixed = Versions.parse("v0.1.0")!!
        assertEquals(plain.major, prefixed.major)
        assertEquals(plain.minor, prefixed.minor)
        assertEquals(plain.patch, prefixed.patch)
        assertEquals(0, prefixed.compareTo(plain))
    }

    @Test fun comparesSemanticVersions() {
        assertTrue(Versions.isNewer("0.1.1", "0.1.0"))
        assertTrue(Versions.isNewer("v0.2.0", "0.1.0"))
        assertTrue(Versions.isNewer("1.0.0", "v0.9.9"))
        assertFalse(Versions.isNewer("0.1.0", "0.1.0"))
        assertFalse(Versions.isNewer("v0.1.0", "0.1.0"))
        assertFalse(Versions.isNewer("0.0.9", "0.1.0"))
        assertFalse(Versions.isNewer("not-a-version", "0.1.0"))
    }

    @Test fun missingReleaseIsHandled() {
        val r = UpdateCheck.evaluate("0.1.0", 404, """{"message":"Not Found"}""")
        assertTrue(r is UpdateResult.Unavailable)
    }

    @Test fun newerReleaseIsDetected() {
        val json = """
            {"tag_name":"v0.2.0","body":"Fixes","html_url":"https://github.com/Rohailghalib/SymDroid/releases/tag/v0.2.0",
             "assets":[{"name":"SymDroid-v0.2.0.apk","browser_download_url":"https://example.test/SymDroid-v0.2.0.apk"}]}
        """.trimIndent()
        val r = UpdateCheck.evaluate("0.1.0", 200, json)
        assertTrue(r is UpdateResult.Available)
        val available = r as UpdateResult.Available
        assertEquals("v0.2.0", available.release.version)
        assertEquals("https://example.test/SymDroid-v0.2.0.apk", available.release.downloadUrl)
    }

    @Test fun currentReleaseIsNotAnUpdate() {
        val json = """{"tag_name":"v0.1.0","body":"First","html_url":"https://github.com/Rohailghalib/SymDroid/releases/tag/v0.1.0"}"""
        val r = UpdateCheck.evaluate("0.1.0", 200, json)
        assertTrue(r is UpdateResult.Current)
    }
}
