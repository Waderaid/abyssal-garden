package com.waderaid.abyssalgarden.vr

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class UpdateAndAudioTest {
    @Test
    fun semverCompareHandlesPrefixesAndMinorPatch() {
        assertTrue(SemVer.compare("v1.2.0", "1.1.9") > 0)
        assertTrue(SemVer.compare("1.0.10", "1.0.2") > 0)
        assertEquals(0, SemVer.compare("v1.0.0", "1.0.0"))
        assertTrue(SemVer.compare("1.0.0", "1.1.0") < 0)
    }

    @Test
    fun releaseParserPrefersReleaseApkAndExtractsChecksumUrl() {
        val json = """
            {
              "tag_name": "v1.3.0",
              "name": "Quest 3 Spatial Atmos Update",
              "body": "Improved overhead surface waves\nMinor shader polish",
              "html_url": "https://github.com/Waderaid/abyssal-garden/releases/tag/v1.3.0",
              "assets": [
                {
                  "name": "app-debug.apk",
                  "browser_download_url": "https://example.com/app-debug.apk",
                  "size": 1000000
                },
                {
                  "name": "abyssal-garden-quest3-release.apk",
                  "browser_download_url": "https://example.com/abyssal-garden-quest3-release.apk",
                  "size": 9500000
                },
                {
                  "name": "SHA256SUMS.txt",
                  "browser_download_url": "https://example.com/SHA256SUMS.txt",
                  "size": 120
                }
              ]
            }
        """.trimIndent()
        val info = UpdateParser.parseReleaseJson(json)
        assertEquals("v1.3.0", info.tagName)
        assertEquals("1.3.0", info.version)
        assertEquals("abyssal-garden-quest3-release.apk", info.apkName)
        assertEquals("https://example.com/abyssal-garden-quest3-release.apk", info.apkUrl)
        assertEquals(9_500_000L, info.apkSizeBytes)
        assertEquals("https://example.com/SHA256SUMS.txt", info.sha256Url)
    }

    @Test
    fun sha256ParserFindsMatchingAssetHash() {
        val hashA = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
        val hashB = "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210"
        val text = """
            $hashA  app-debug.apk
            $hashB *abyssal-garden-quest3-release.apk
        """.trimIndent()
        assertEquals(hashB, UpdateParser.findExpectedSha256(text, "abyssal-garden-quest3-release.apk"))
        assertNull(UpdateParser.findExpectedSha256("not a checksum line", "abyssal-garden-quest3-release.apk"))
    }

    @Test
    fun atmosCodecDetectorIdentifiesJocAndEac3AndSpatializer() {
        val full = AtmosCodecDetector.detectFromMimeTypes(listOf("audio/opus", "audio/eac3-joc"), true, true)
        assertTrue(full.hasDolbyAtmosJoc)
        assertTrue(full.hasDolbyDdpEac3)
        assertTrue(full.hasSystemSpatializer)
        assertTrue(full.badgeText().contains("Atmos"))

        val ddp = AtmosCodecDetector.detectFromMimeTypes(listOf("audio/eac3"), false, false)
        assertFalse(ddp.hasDolbyAtmosJoc)
        assertTrue(ddp.hasDolbyDdpEac3)
        assertTrue(ddp.badgeText().contains("DD+"))

        val bino = AtmosCodecDetector.detectFromMimeTypes(listOf("audio/aac"), false, false)
        assertFalse(bino.hasDolbyDdpEac3)
        assertFalse(bino.hasSystemSpatializer)
        assertNotNull(bino.badgeText())
    }
}
