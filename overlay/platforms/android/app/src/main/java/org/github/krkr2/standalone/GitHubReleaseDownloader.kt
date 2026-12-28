package org.github.krkr2.standalone

import android.os.StatFs
import org.json.JSONArray
import org.json.JSONObject
import java.io.BufferedInputStream
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest
import java.util.concurrent.atomic.AtomicBoolean

data class ManifestEntry(
    val name: String,
    val size: Long,
    val sha256: String,
    val required: Boolean,
    val priority: Int,
)

data class GameManifest(
    val schemaVersion: Int,
    val gameId: String,
    val title: String,
    val version: String,
    val releaseTag: String,
    val entryArchive: String,
    val totalSize: Long,
    val files: List<ManifestEntry>,
) {
    fun toJsonString(): String {
        val arr = JSONArray()
        for (f in files) {
            arr.put(
                JSONObject()
                    .put("name", f.name)
                    .put("size", f.size)
                    .put("sha256", f.sha256)
                    .put("required", f.required)
                    .put("priority", f.priority)
            )
        }
        return JSONObject()
            .put("schemaVersion", schemaVersion)
            .put("gameId", gameId)
            .put("title", title)
            .put("version", version)
            .put("releaseTag", releaseTag)
            .put("entryArchive", entryArchive)
            .put("totalSize", totalSize)
            .put("files", arr)
            .toString(2)
    }

    companion object {
        fun parse(jsonText: String): GameManifest {
            val root = JSONObject(jsonText)
            val arr = root.getJSONArray("files")
            val list = ArrayList<ManifestEntry>(arr.length())
            for (i in 0 until arr.length()) {
                val obj = arr.getJSONObject(i)
                list.add(
                    ManifestEntry(
                        name = obj.getString("name"),
                        size = obj.getLong("size"),
                        sha256 = obj.getString("sha256").lowercase(),
                        required = obj.optBoolean("required", true),
                        priority = obj.optInt("priority", 1),
                    )
                )
            }
            return GameManifest(
                schemaVersion = root.optInt("schemaVersion", 1),
                gameId = root.optString("gameId", "maid-kyouiku-vn"),
                title = root.optString("title", "Maid Kyouiku"),
                version = root.optString("version", "1.0.0"),
                releaseTag = root.optString("releaseTag", "v1.0.0"),
                entryArchive = root.optString("entryArchive", "data.xp3"),
                totalSize = root.optLong("totalSize", list.sumOf { it.size }),
                files = list,
            )
        }
    }
}

data class DownloadPlan(
    val manifest: GameManifest,
    val pendingFiles: List<ManifestEntry>,
    val alreadyVerifiedBytes: Long,
    val remainingBytes: Long,
    val availableSpaceBytes: Long,
)

data class TransferProgress(
    val phase: Phase,
    val currentFileName: String,
    val currentFileIndex: Int,
    val totalFilesToProcess: Int,
    val overallBytesDone: Long,
    val overallBytesTotal: Long,
    val fileBytesDone: Long,
    val fileBytesTotal: Long,
    val speedBytesPerSec: Long,
) {
    enum class Phase {
        CONNECTING,
        DOWNLOADING,
        VERIFYING,
    }
}

class StorageSpaceException(val neededBytes: Long, val availableBytes: Long) :
    IOException("Không đủ dung lượng trống")

class CancelledException : IOException("Đã tạm dừng tải xuống")

class GitHubReleaseDownloader(
    private val owner: String,
    private val repo: String,
    private val releaseTag: String,
) {
    companion object {
        private const val USER_AGENT = "MaidKyouiku-Android/1.0"
        private const val VERIFIED_MANIFEST_FILE = "verified_manifest.json"
        private const val PART_SUFFIX = ".part"
        private const val SAFETY_MARGIN_BYTES = 256L * 1024L * 1024L
        private const val MAX_FILE_RETRIES = 4
        private const val MAX_REDIRECTS = 6
        private const val BUFFER_SIZE = 128 * 1024
    }

    private fun directAssetUrl(fileName: String): String =
        "https://github.com/$owner/$repo/releases/download/$releaseTag/$fileName"

    fun isLocalDataReady(gameDir: File): Boolean {
        val verifiedFile = File(gameDir, VERIFIED_MANIFEST_FILE)
        if (!verifiedFile.isFile) return false
        val manifest = runCatching { GameManifest.parse(verifiedFile.readText()) }.getOrNull()
            ?: return false
        if (manifest.files.isEmpty()) return false
        val entry = File(gameDir, manifest.entryArchive)
        if (!entry.isFile || entry.length() <= 0L) return false
        return manifest.files.filter { it.required }.all { item ->
            val f = File(gameDir, item.name)
            f.isFile && f.length() == item.size
        }
    }

    fun loadVerifiedManifest(gameDir: File): GameManifest? {
        val f = File(gameDir, VERIFIED_MANIFEST_FILE)
        if (!f.isFile) return null
        return runCatching { GameManifest.parse(f.readText()) }.getOrNull()
    }

    fun getAvailableBytes(dir: File): Long {
        dir.mkdirs()
        return try {
            StatFs(dir.absolutePath).availableBytes
        } catch (_: Throwable) {
            0L
        }
    }

    fun fetchRemoteManifest(timeoutMs: Int = 20_000): GameManifest {
        val finalUrl = resolveRedirects(directAssetUrl("manifest.json"), timeoutMs)
        val conn = (URL(finalUrl).openConnection() as HttpURLConnection).apply {
            requestMethod = "GET"
            connectTimeout = timeoutMs
            readTimeout = timeoutMs
            setRequestProperty("User-Agent", USER_AGENT)
            instanceFollowRedirects = true
        }
        try {
            val code = conn.responseCode
            if (code !in 200..299) {
                throw IOException("Không tải được manifest.json từ máy chủ (HTTP $code)")
            }
            val text = conn.inputStream.bufferedReader().use { it.readText() }
            return GameManifest.parse(text)
        } finally {
            conn.disconnect()
        }
    }

    fun buildPlan(
        gameDir: File,
        forceFullRehash: Boolean = false,
        timeoutMs: Int = 20_000,
        onStatus: (String) -> Unit = {},
    ): DownloadPlan {
        gameDir.mkdirs()
        onStatus("Đang kiểm tra danh sách tài nguyên game...")
        val remoteManifest = fetchRemoteManifest(timeoutMs)
        val verifiedLocal = loadVerifiedManifest(gameDir)
        val verifiedMap = verifiedLocal?.files?.associateBy { it.name }.orEmpty()

        val pending = mutableListOf<ManifestEntry>()
        var verifiedBytes = 0L

        val ordered = remoteManifest.files
            .filter { it.required }
            .sortedWith(compareBy<ManifestEntry> { it.priority }.thenBy { it.size })

        for (entry in ordered) {
            val localFile = File(gameDir, entry.name)
            val prevVerified = verifiedMap[entry.name]
            val fastValid = !forceFullRehash &&
                localFile.isFile &&
                localFile.length() == entry.size &&
                prevVerified != null &&
                prevVerified.sha256.equals(entry.sha256, ignoreCase = true)

            if (fastValid) {
                verifiedBytes += entry.size
                continue
            }

            if (localFile.isFile && localFile.length() == entry.size) {
                onStatus("Đang kiểm tra toàn vẹn ${entry.name}...")
                val localHash = computeSha256(localFile)
                if (localHash.equals(entry.sha256, ignoreCase = true)) {
                    verifiedBytes += entry.size
                    continue
                }
            }
            pending.add(entry)
        }

        val remainingFromPartial = pending.sumOf { entry ->
            val part = File(gameDir, entry.name + PART_SUFFIX)
            val alreadyPart = if (part.isFile && part.length() in 1L..entry.size) part.length() else 0L
            (entry.size - alreadyPart).coerceAtLeast(0L)
        }
        val avail = getAvailableBytes(gameDir)

        if (pending.isEmpty()) {
            saveVerifiedManifest(gameDir, remoteManifest)
        }

        return DownloadPlan(
            manifest = remoteManifest,
            pendingFiles = pending,
            alreadyVerifiedBytes = verifiedBytes,
            remainingBytes = remainingFromPartial,
            availableSpaceBytes = avail,
        )
    }

    fun executePlan(
        gameDir: File,
        plan: DownloadPlan,
        cancelled: AtomicBoolean,
        onProgress: (TransferProgress) -> Unit,
    ) {
        gameDir.mkdirs()
        val neededWithMargin = plan.remainingBytes + SAFETY_MARGIN_BYTES
        val avail = getAvailableBytes(gameDir)
        if (avail > 0L && avail < neededWithMargin) {
            throw StorageSpaceException(neededWithMargin, avail)
        }

        val totalOverall = plan.manifest.files.filter { it.required }.sumOf { it.size }
        val completedEntries = LinkedHashMap<String, ManifestEntry>()
        loadVerifiedManifest(gameDir)?.files?.forEach { completedEntries[it.name] = it }

        var completedBytes = plan.alreadyVerifiedBytes
        val totalPending = plan.pendingFiles.size

        for ((idx, entry) in plan.pendingFiles.withIndex()) {
            if (cancelled.get()) throw CancelledException()

            downloadAndVerifySingleFile(
                gameDir = gameDir,
                entry = entry,
                fileIndex = idx + 1,
                totalFiles = totalPending,
                baseCompletedBytes = completedBytes,
                totalOverallBytes = totalOverall,
                cancelled = cancelled,
                onProgress = onProgress,
            )

            completedBytes += entry.size
            completedEntries[entry.name] = entry
            val partialVerified = plan.manifest.copy(files = completedEntries.values.toList())
            saveVerifiedManifest(gameDir, partialVerified)
        }

        saveVerifiedManifest(gameDir, plan.manifest)
    }

    fun verifyAllLocalFiles(
        gameDir: File,
        cancelled: AtomicBoolean,
        onProgress: (TransferProgress) -> Unit,
    ): List<String> {
        val verified = loadVerifiedManifest(gameDir) ?: return listOf("manifest.json")
        val corrupt = mutableListOf<String>()
        val required = verified.files.filter { it.required }
        val totalBytes = required.sumOf { it.size }
        var doneBytes = 0L

        for ((idx, entry) in required.withIndex()) {
            if (cancelled.get()) throw CancelledException()
            val file = File(gameDir, entry.name)
            if (!file.isFile || file.length() != entry.size) {
                corrupt.add(entry.name)
                continue
            }
            val hash = computeSha256(file, cancelled) { readSoFar ->
                onProgress(
                    TransferProgress(
                        phase = TransferProgress.Phase.VERIFYING,
                        currentFileName = entry.name,
                        currentFileIndex = idx + 1,
                        totalFilesToProcess = required.size,
                        overallBytesDone = doneBytes + readSoFar,
                        overallBytesTotal = totalBytes,
                        fileBytesDone = readSoFar,
                        fileBytesTotal = entry.size,
                        speedBytesPerSec = 0L,
                    )
                )
            }
            if (!hash.equals(entry.sha256, ignoreCase = true)) {
                corrupt.add(entry.name)
                file.delete()
            }
            doneBytes += entry.size
        }
        return corrupt
    }

    private fun downloadAndVerifySingleFile(
        gameDir: File,
        entry: ManifestEntry,
        fileIndex: Int,
        totalFiles: Int,
        baseCompletedBytes: Long,
        totalOverallBytes: Long,
        cancelled: AtomicBoolean,
        onProgress: (TransferProgress) -> Unit,
    ) {
        val partFile = File(gameDir, entry.name + PART_SUFFIX)
        val finalFile = File(gameDir, entry.name)
        var lastError: Throwable? = null

        for (attempt in 1..MAX_FILE_RETRIES) {
            if (cancelled.get()) throw CancelledException()
            try {
                var offset = if (partFile.isFile) partFile.length() else 0L
                if (offset > entry.size) {
                    partFile.delete()
                    offset = 0L
                }

                if (offset < entry.size) {
                    onProgress(
                        TransferProgress(
                            phase = TransferProgress.Phase.CONNECTING,
                            currentFileName = entry.name,
                            currentFileIndex = fileIndex,
                            totalFilesToProcess = totalFiles,
                            overallBytesDone = baseCompletedBytes + offset,
                            overallBytesTotal = totalOverallBytes,
                            fileBytesDone = offset,
                            fileBytesTotal = entry.size,
                            speedBytesPerSec = 0L,
                        )
                    )
                    val cdnUrl = resolveRedirects(directAssetUrl(entry.name), 25_000)
                    streamFromUrl(
                        url = cdnUrl,
                        partFile = partFile,
                        initialOffset = offset,
                        expectedSize = entry.size,
                        entryName = entry.name,
                        fileIndex = fileIndex,
                        totalFiles = totalFiles,
                        baseCompletedBytes = baseCompletedBytes,
                        totalOverallBytes = totalOverallBytes,
                        cancelled = cancelled,
                        onProgress = onProgress,
                    )
                }

                if (cancelled.get()) throw CancelledException()
                if (partFile.length() != entry.size) {
                    throw IOException(
                        "Tải chưa hoàn tất ${entry.name} (${partFile.length()}/${entry.size} bytes)"
                    )
                }

                val actualHash = computeSha256(partFile, cancelled) { verifiedSoFar ->
                    onProgress(
                        TransferProgress(
                            phase = TransferProgress.Phase.VERIFYING,
                            currentFileName = entry.name,
                            currentFileIndex = fileIndex,
                            totalFilesToProcess = totalFiles,
                            overallBytesDone = baseCompletedBytes + entry.size,
                            overallBytesTotal = totalOverallBytes,
                            fileBytesDone = verifiedSoFar,
                            fileBytesTotal = entry.size,
                            speedBytesPerSec = 0L,
                        )
                    )
                }

                if (!actualHash.equals(entry.sha256, ignoreCase = true)) {
                    partFile.delete()
                    throw IOException("Sai mã kiểm tra SHA-256 cho ${entry.name}, đang tải lại...")
                }

                if (finalFile.exists() && !finalFile.delete()) {
                    throw IOException("Không thể ghi đè file cũ ${entry.name}")
                }
                if (!partFile.renameTo(finalFile)) {
                    throw IOException("Không thể hoàn tất lưu file ${entry.name}")
                }
                return
            } catch (e: CancelledException) {
                throw e
            } catch (e: Throwable) {
                lastError = e
                if (attempt == MAX_FILE_RETRIES) break
                try {
                    Thread.sleep(1500L * attempt)
                } catch (_: InterruptedException) {
                    throw CancelledException()
                }
            }
        }
        throw IOException("Tải ${entry.name} thất bại sau $MAX_FILE_RETRIES lần thử: ${lastError?.message}", lastError)
    }

    private fun resolveRedirects(startUrl: String, timeoutMs: Int): String {
        var current = startUrl
        for (hop in 0 until MAX_REDIRECTS) {
            val conn = (URL(current).openConnection() as HttpURLConnection).apply {
                requestMethod = "HEAD"
                connectTimeout = timeoutMs
                readTimeout = timeoutMs
                setRequestProperty("User-Agent", USER_AGENT)
                instanceFollowRedirects = false
            }
            try {
                val code = conn.responseCode
                if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
                    val location = conn.getHeaderField("Location")
                    if (location.isNullOrBlank()) {
                        throw IOException("Chuyển hướng thiếu Location (HTTP $code)")
                    }
                    current = URL(URL(current), location).toString()
                    continue
                }
                if (code in 200..299 || code == 405) {
                    return current
                }
                throw IOException("Máy chủ trả lỗi HTTP $code khi truy cập tài nguyên")
            } finally {
                conn.disconnect()
            }
        }
        return current
    }

    private fun streamFromUrl(
        url: String,
        partFile: File,
        initialOffset: Long,
        expectedSize: Long,
        entryName: String,
        fileIndex: Int,
        totalFiles: Int,
        baseCompletedBytes: Long,
        totalOverallBytes: Long,
        cancelled: AtomicBoolean,
        onProgress: (TransferProgress) -> Unit,
    ) {
        val conn = (URL(url).openConnection() as HttpURLConnection).apply {
            requestMethod = "GET"
            connectTimeout = 25_000
            readTimeout = 45_000
            setRequestProperty("User-Agent", USER_AGENT)
            instanceFollowRedirects = true
            if (initialOffset > 0L) {
                setRequestProperty("Range", "bytes=$initialOffset-")
            }
        }
        try {
            val code = conn.responseCode
            val appendMode: Boolean
            var currentOffset: Long
            when {
                code == 206 && initialOffset > 0L -> {
                    appendMode = true
                    currentOffset = initialOffset
                }
                code in 200..299 -> {
                    appendMode = false
                    currentOffset = 0L
                }
                code == 416 && initialOffset == expectedSize -> {
                    return
                }
                else -> {
                    throw IOException("Máy chủ lưu trữ trả lỗi HTTP $code cho $entryName")
                }
            }

            val buffer = ByteArray(BUFFER_SIZE)
            var lastTickNs = System.nanoTime()
            var bytesSinceTick = 0L
            var smoothSpeed = 0L

            BufferedInputStream(conn.inputStream, BUFFER_SIZE).use { input ->
                FileOutputStream(partFile, appendMode).use { output ->
                    while (true) {
                        if (cancelled.get()) {
                            output.flush()
                            throw CancelledException()
                        }
                        val n = input.read(buffer)
                        if (n < 0) break
                        if (n == 0) continue
                        output.write(buffer, 0, n)
                        currentOffset += n
                        bytesSinceTick += n

                        val nowNs = System.nanoTime()
                        val elapsedMs = (nowNs - lastTickNs) / 1_000_000L
                        if (elapsedMs >= 180L || currentOffset >= expectedSize) {
                            val instantSpeed = if (elapsedMs > 0L) (bytesSinceTick * 1000L) / elapsedMs else 0L
                            smoothSpeed = if (smoothSpeed == 0L) instantSpeed else (smoothSpeed * 7 + instantSpeed * 3) / 10
                            lastTickNs = nowNs
                            bytesSinceTick = 0L
                            onProgress(
                                TransferProgress(
                                    phase = TransferProgress.Phase.DOWNLOADING,
                                    currentFileName = entryName,
                                    currentFileIndex = fileIndex,
                                    totalFilesToProcess = totalFiles,
                                    overallBytesDone = baseCompletedBytes + currentOffset,
                                    overallBytesTotal = totalOverallBytes,
                                    fileBytesDone = currentOffset,
                                    fileBytesTotal = expectedSize,
                                    speedBytesPerSec = smoothSpeed,
                                )
                            )
                        }
                    }
                    output.flush()
                }
            }
        } finally {
            conn.disconnect()
        }
    }

    private fun saveVerifiedManifest(gameDir: File, manifest: GameManifest) {
        val tmp = File(gameDir, "$VERIFIED_MANIFEST_FILE.tmp")
        val target = File(gameDir, VERIFIED_MANIFEST_FILE)
        tmp.writeText(manifest.toJsonString())
        if (target.exists()) target.delete()
        tmp.renameTo(target)
    }

    private fun computeSha256(
        file: File,
        cancelled: AtomicBoolean? = null,
        onBytes: (Long) -> Unit = {},
    ): String {
        val md = MessageDigest.getInstance("SHA-256")
        val buf = ByteArray(256 * 1024)
        var total = 0L
        var lastReport = 0L
        FileInputStream(file).use { fis ->
            while (true) {
                if (cancelled?.get() == true) throw CancelledException()
                val n = fis.read(buf)
                if (n < 0) break
                if (n > 0) {
                    md.update(buf, 0, n)
                    total += n
                    if (total - lastReport >= 4L * 1024L * 1024L) {
                        lastReport = total
                        onBytes(total)
                    }
                }
            }
        }
        onBytes(total)
        val digest = md.digest()
        val sb = StringBuilder(digest.size * 2)
        for (b in digest) {
            sb.append(Character.forDigit((b.toInt() shr 4) and 0xF, 16))
            sb.append(Character.forDigit(b.toInt() and 0xF, 16))
        }
        return sb.toString()
    }
}
