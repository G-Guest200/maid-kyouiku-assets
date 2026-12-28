package org.github.krkr2.standalone

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.nio.file.Files
import java.security.MessageDigest
import java.util.concurrent.atomic.AtomicBoolean

class GitHubReleaseDownloaderTest {
    private fun sha256Hex(bytes: ByteArray): String =
        MessageDigest.getInstance("SHA-256").digest(bytes).joinToString("") { "%02x".format(it) }

    @Test
    fun manifestRoundTripAndLocalVerification() {
        val dir = Files.createTempDirectory("mk_dl_test").toFile()
        try {
            val dataBytes = "maid-kyouiku-data-test".toByteArray()
            val patchBytes = "maid-kyouiku-patch-test".toByteArray()
            File(dir, "data.xp3").writeBytes(dataBytes)
            File(dir, "patch.xp3").writeBytes(patchBytes)

            val manifest = GameManifest(
                schemaVersion = 1,
                gameId = "maid-kyouiku-vn",
                title = "Maid Kyouiku",
                version = "1.0.0",
                releaseTag = "v1.0.0",
                entryArchive = "data.xp3",
                totalSize = (dataBytes.size + patchBytes.size).toLong(),
                files = listOf(
                    ManifestEntry("data.xp3", dataBytes.size.toLong(), sha256Hex(dataBytes), true, 0),
                    ManifestEntry("patch.xp3", patchBytes.size.toLong(), sha256Hex(patchBytes), true, 0),
                ),
            )
            val parsed = GameManifest.parse(manifest.toJsonString())
            assertEquals(2, parsed.files.size)
            assertEquals(manifest.files[0].sha256, parsed.files[0].sha256)

            val dl = GitHubReleaseDownloader("G-Guest200", "maid-kyouiku-assets", "v1.0.0")
            assertFalse(dl.isLocalDataReady(dir))

            File(dir, "verified_manifest.json").writeText(parsed.toJsonString())
            assertTrue(dl.isLocalDataReady(dir))
            assertTrue(dl.verifyAllLocalFiles(dir, AtomicBoolean(false)) {}.isEmpty())

            // Corrupt patch.xp3 (same size, wrong content) and ensure verify catches & removes it
            File(dir, "patch.xp3").writeBytes("XXXX-kyouiku-patch-test".toByteArray())
            val corrupt = dl.verifyAllLocalFiles(dir, AtomicBoolean(false)) {}
            assertEquals(listOf("patch.xp3"), corrupt)
            assertFalse(File(dir, "patch.xp3").exists())
            assertFalse(dl.isLocalDataReady(dir))
        } finally {
            dir.deleteRecursively()
        }
    }
}
