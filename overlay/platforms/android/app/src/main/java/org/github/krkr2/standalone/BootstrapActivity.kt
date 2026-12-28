package org.github.krkr2.standalone

import android.content.Intent
import android.os.Build
import android.os.Bundle
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Build
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import org.github.krkr2.BuildConfig
import org.github.krkr2.GameActivity
import org.github.krkr2.R
import java.io.File
import java.util.Locale
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean

class BootstrapActivity : ComponentActivity() {
    internal sealed interface UiState {
        data class Checking(val message: String) : UiState
        data class ConfirmDownload(val plan: DownloadPlan) : UiState
        data class Downloading(val progress: TransferProgress) : UiState
        data class Paused(val plan: DownloadPlan, val lastProgress: TransferProgress?) : UiState
        data class Error(val message: String) : UiState
        data class Launching(val message: String) : UiState
    }

    private val worker = Executors.newSingleThreadExecutor()
    private val cancelled = AtomicBoolean(false)
    private val downloader = GitHubReleaseDownloader(
        owner = BuildConfig.GITHUB_OWNER,
        repo = BuildConfig.GITHUB_REPO,
        releaseTag = BuildConfig.GITHUB_RELEASE_TAG,
    )

    private var uiState by mutableStateOf<UiState>(UiState.Checking("Đang kiểm tra tài nguyên game..."))
    private var lastTransferProgress: TransferProgress? = null

    private fun gameDataDir(): File {
        val base = getExternalFilesDir(null) ?: filesDir
        return File(base, "game").apply { mkdirs() }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            window.attributes = window.attributes.apply {
                layoutInDisplayCutoutMode =
                    WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
            }
        }
        hideSystemBars()

        setContent {
            val scheme = darkColorScheme(
                primary = Color(0xFFE0A96D),
                onPrimary = Color(0xFF211108),
                secondary = Color(0xFFC84B68),
                surface = Color(0xFF160C12),
                background = Color(0xFF0E070B),
            )
            MaterialTheme(colorScheme = scheme) {
                BootstrapScreen(
                    state = uiState,
                    releaseTag = BuildConfig.GITHUB_RELEASE_TAG,
                    hasLocalReady = downloader.isLocalDataReady(gameDataDir()),
                    onStartDownload = { plan -> startDownload(plan) },
                    onPauseDownload = { pauseDownload() },
                    onResumeDownload = { plan -> startDownload(plan) },
                    onRetry = { checkAndPrepare(allowOfflineBypass = false) },
                    onLaunchOffline = { launchGameNow() },
                    onVerifyIntegrity = { runIntegrityCheck() },
                )
            }
        }

        checkAndPrepare(allowOfflineBypass = true)
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) hideSystemBars()
    }

    override fun onDestroy() {
        cancelled.set(true)
        worker.shutdownNow()
        super.onDestroy()
    }

    private fun hideSystemBars() {
        WindowInsetsControllerCompat(window, window.decorView).apply {
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            hide(WindowInsetsCompat.Type.systemBars())
        }
    }

    private fun setKeepScreenOn(enable: Boolean) {
        runOnUiThread {
            if (enable) {
                window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
            } else {
                window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
            }
        }
    }

    private fun checkAndPrepare(allowOfflineBypass: Boolean) {
        cancelled.set(false)
        val dir = gameDataDir()
        val localReady = downloader.isLocalDataReady(dir)

        uiState = UiState.Checking(
            if (localReady) "Đang kiểm tra bản cập nhật..." else "Đang kết nối máy chủ tài nguyên..."
        )

        worker.execute {
            try {
                val plan = downloader.buildPlan(
                    gameDir = dir,
                    forceFullRehash = false,
                    timeoutMs = if (localReady && allowOfflineBypass) 6_000 else 25_000,
                    onStatus = { msg -> runOnUiThread { uiState = UiState.Checking(msg) } },
                )
                runOnUiThread {
                    if (plan.pendingFiles.isEmpty()) {
                        launchGameNow()
                    } else {
                        uiState = UiState.ConfirmDownload(plan)
                    }
                }
            } catch (e: Throwable) {
                runOnUiThread {
                    if (localReady && allowOfflineBypass) {
                        launchGameNow()
                    } else {
                        uiState = UiState.Error(
                            message = e.message ?: "Không thể kết nối tới máy chủ tài nguyên."
                        )
                    }
                }
            }
        }
    }

    private fun startDownload(plan: DownloadPlan) {
        cancelled.set(false)
        setKeepScreenOn(true)
        val dir = gameDataDir()

        uiState = UiState.Downloading(
            TransferProgress(
                phase = TransferProgress.Phase.CONNECTING,
                currentFileName = plan.pendingFiles.firstOrNull()?.name.orEmpty(),
                currentFileIndex = 1,
                totalFilesToProcess = plan.pendingFiles.size,
                overallBytesDone = plan.alreadyVerifiedBytes,
                overallBytesTotal = plan.manifest.totalSize,
                fileBytesDone = 0L,
                fileBytesTotal = plan.pendingFiles.firstOrNull()?.size ?: 0L,
                speedBytesPerSec = 0L,
            )
        )

        worker.execute {
            try {
                downloader.executePlan(
                    gameDir = dir,
                    plan = plan,
                    cancelled = cancelled,
                    onProgress = { progress ->
                        lastTransferProgress = progress
                        runOnUiThread { uiState = UiState.Downloading(progress) }
                    },
                )
                setKeepScreenOn(false)
                runOnUiThread { launchGameNow() }
            } catch (_: CancelledException) {
                setKeepScreenOn(false)
                runOnUiThread {
                    uiState = UiState.Paused(plan, lastTransferProgress)
                }
            } catch (e: StorageSpaceException) {
                setKeepScreenOn(false)
                runOnUiThread {
                    uiState = UiState.Error(
                        message = "Bộ nhớ trống không đủ. Cần khoảng ${formatBytes(e.neededBytes)}, hiện còn ${formatBytes(e.availableBytes)}."
                    )
                }
            } catch (e: Throwable) {
                setKeepScreenOn(false)
                runOnUiThread {
                    uiState = UiState.Error(
                        message = e.message ?: "Tải dữ liệu thất bại. Tiến trình đã tải được lưu lại để tải tiếp."
                    )
                }
            }
        }
    }

    private fun pauseDownload() {
        cancelled.set(true)
    }

    private fun runIntegrityCheck() {
        val dir = gameDataDir()
        if (!downloader.isLocalDataReady(dir)) {
            checkAndPrepare(allowOfflineBypass = false)
            return
        }
        cancelled.set(false)
        setKeepScreenOn(true)
        worker.execute {
            try {
                val corrupt = downloader.verifyAllLocalFiles(dir, cancelled) { progress ->
                    runOnUiThread { uiState = UiState.Downloading(progress) }
                }
                setKeepScreenOn(false)
                runOnUiThread {
                    if (corrupt.isEmpty()) {
                        launchGameNow()
                    } else {
                        checkAndPrepare(allowOfflineBypass = false)
                    }
                }
            } catch (_: CancelledException) {
                setKeepScreenOn(false)
                runOnUiThread { checkAndPrepare(allowOfflineBypass = true) }
            } catch (e: Throwable) {
                setKeepScreenOn(false)
                runOnUiThread {
                    uiState = UiState.Error(e.message ?: "Lỗi kiểm tra toàn vẹn dữ liệu.")
                }
            }
        }
    }

    private fun launchGameNow() {
        val dir = gameDataDir()
        val manifest = downloader.loadVerifiedManifest(dir)
        val entryName = manifest?.entryArchive ?: "data.xp3"
        val entryFile = File(dir, entryName)
        if (!entryFile.isFile) {
            uiState = UiState.Error("Thiếu file khởi động $entryName. Vui lòng tải lại dữ liệu.")
            return
        }
        uiState = UiState.Launching("Đang khởi động Maid Kyouiku...")
        val saveDir = File(dir, "savedata").apply { mkdirs() }
        val intent = Intent(this, GameActivity::class.java)
            .putExtra(GameActivity.EXTRA_ARGUMENTS, arrayOf(entryFile.absolutePath))
            .putExtra(GameActivity.EXTRA_TITLE, getString(R.string.app_name))
            .putExtra(GameActivity.EXTRA_LOG_DIR, saveDir.absolutePath)
        startActivity(intent)
        finish()
    }
}

@Composable
private fun BootstrapScreen(
    state: BootstrapActivity.UiState,
    releaseTag: String,
    hasLocalReady: Boolean,
    onStartDownload: (DownloadPlan) -> Unit,
    onPauseDownload: () -> Unit,
    onResumeDownload: (DownloadPlan) -> Unit,
    onRetry: () -> Unit,
    onLaunchOffline: () -> Unit,
    onVerifyIntegrity: () -> Unit,
) {
    Box(modifier = Modifier.fillMaxSize().background(Color(0xFF0E070B))) {
        Image(
            painter = painterResource(id = R.drawable.bg_downloader),
            contentDescription = null,
            contentScale = ContentScale.Crop,
            modifier = Modifier.fillMaxSize(),
        )

        // Subtle vignette + rich bottom scrim for Genshin-style readability
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(
                    Brush.verticalGradient(
                        0.0f to Color(0x880E070B),
                        0.38f to Color(0x220E070B),
                        0.68f to Color(0xCC12080E),
                        1.0f to Color(0xF50E060A),
                    )
                )
        )

        // Top HUD bar: Game Title + Repair Icon
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .align(Alignment.TopCenter)
                .padding(start = 36.dp, end = 28.dp, top = 14.dp, bottom = 8.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column {
                Text(
                    text = "MAID KYOUIKU",
                    color = Color(0xFFF6E7D4),
                    fontSize = 20.sp,
                    fontWeight = FontWeight.Bold,
                    letterSpacing = 2.sp,
                )
                Text(
                    text = "Giáo Dục Hầu Gái · Việt Hóa · $releaseTag · Native Vulkan",
                    color = Color(0xCCDFC7B0),
                    fontSize = 12.sp,
                )
            }

            if (hasLocalReady && state !is BootstrapActivity.UiState.Downloading) {
                Surface(
                    color = Color(0x991C0E16),
                    shape = CircleShape,
                    border = BorderStroke(1.dp, Color(0x55E0A96D)),
                ) {
                    IconButton(onClick = onVerifyIntegrity) {
                        Icon(
                            Icons.Default.Build,
                            contentDescription = "Kiểm tra toàn vẹn dữ liệu",
                            tint = Color(0xFFF3D5B0),
                        )
                    }
                }
            }
        }

        // Bottom Genshin-style HUD
        when (state) {
            is BootstrapActivity.UiState.Checking,
            is BootstrapActivity.UiState.Launching -> {
                val text = when (state) {
                    is BootstrapActivity.UiState.Checking -> state.message
                    is BootstrapActivity.UiState.Launching -> state.message
                    else -> ""
                }
                Column(
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .fillMaxWidth()
                        .padding(horizontal = 36.dp, vertical = 26.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        CircularProgressIndicator(
                            modifier = Modifier.size(18.dp),
                            strokeWidth = 2.dp,
                            color = Color(0xFFE0A96D),
                        )
                        Spacer(Modifier.width(12.dp))
                        Text(
                            text = text,
                            color = Color(0xFFF6E7D4),
                            fontSize = 14.sp,
                            fontWeight = FontWeight.Medium,
                        )
                    }
                    Spacer(Modifier.height(12.dp))
                    LinearProgressIndicator(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(4.dp)
                            .clip(RoundedCornerShape(2.dp)),
                        color = Color(0xFFE0A96D),
                        trackColor = Color(0x44FFFFFF),
                    )
                }
            }

            is BootstrapActivity.UiState.ConfirmDownload -> {
                val plan = state.plan
                val fileCount = plan.pendingFiles.size
                Surface(
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .fillMaxWidth()
                        .widthIn(max = 780.dp)
                        .padding(horizontal = 36.dp, vertical = 20.dp),
                    color = Color(0xE0180B12),
                    shape = RoundedCornerShape(16.dp),
                    border = BorderStroke(1.dp, Color(0x66E0A96D)),
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 22.dp, vertical = 16.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = "Tải tài nguyên trò chơi",
                                color = Color(0xFFF6E7D4),
                                fontSize = 16.sp,
                                fontWeight = FontWeight.Bold,
                            )
                            Spacer(Modifier.height(4.dp))
                            Text(
                                text = "Cần tải $fileCount gói dữ liệu (${formatBytes(plan.remainingBytes)}) · Bộ nhớ trống: ${formatBytes(plan.availableSpaceBytes)} · Hỗ trợ tạm dừng & tải tiếp.",
                                color = Color(0xCCDFC7B0),
                                fontSize = 12.sp,
                            )
                        }
                        Spacer(Modifier.width(16.dp))
                        Button(
                            onClick = { onStartDownload(plan) },
                            colors = ButtonDefaults.buttonColors(
                                containerColor = Color(0xFFE0A96D),
                                contentColor = Color(0xFF211108),
                            ),
                            shape = RoundedCornerShape(10.dp),
                        ) {
                            Icon(Icons.Default.PlayArrow, contentDescription = null, modifier = Modifier.size(18.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("Bắt đầu tải", fontWeight = FontWeight.Bold)
                        }
                    }
                }
            }

            is BootstrapActivity.UiState.Downloading -> {
                val p = state.progress
                val ratio = if (p.overallBytesTotal > 0L) {
                    (p.overallBytesDone.toFloat() / p.overallBytesTotal.toFloat()).coerceIn(0f, 1f)
                } else 0f
                val pctText = String.format(Locale.US, "%.1f%%", ratio * 100f)
                val statusLabel = when (p.phase) {
                    TransferProgress.Phase.CONNECTING ->
                        "Đang kết nối gói (${p.currentFileIndex}/${p.totalFilesToProcess}): ${p.currentFileName}"
                    TransferProgress.Phase.DOWNLOADING ->
                        "Đang tải tài nguyên (${p.currentFileIndex}/${p.totalFilesToProcess}): ${p.currentFileName}"
                    TransferProgress.Phase.VERIFYING ->
                        "Đang kiểm tra toàn vẹn SHA-256 (${p.currentFileIndex}/${p.totalFilesToProcess}): ${p.currentFileName}"
                }
                val etaText = if (p.phase == TransferProgress.Phase.DOWNLOADING && p.speedBytesPerSec > 0L) {
                    val rem = (p.overallBytesTotal - p.overallBytesDone).coerceAtLeast(0L)
                    " · Còn ~${formatDuration(rem / p.speedBytesPerSec)}"
                } else ""
                val speedText = if (p.phase == TransferProgress.Phase.DOWNLOADING && p.speedBytesPerSec > 0L) {
                    " · ${formatBytes(p.speedBytesPerSec)}/s"
                } else ""

                Column(
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .fillMaxWidth()
                        .padding(horizontal = 36.dp, vertical = 22.dp),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = statusLabel,
                                color = Color(0xFFF6E7D4),
                                fontSize = 14.sp,
                                fontWeight = FontWeight.SemiBold,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                            Spacer(Modifier.height(3.dp))
                            Text(
                                text = "$pctText · ${formatBytes(p.overallBytesDone)} / ${formatBytes(p.overallBytesTotal)}$speedText$etaText",
                                color = Color(0xCCDFC7B0),
                                fontSize = 12.sp,
                            )
                        }
                        Spacer(Modifier.width(12.dp))
                        OutlinedButton(
                            onClick = onPauseDownload,
                            border = BorderStroke(1.dp, Color(0x88E0A96D)),
                            shape = RoundedCornerShape(10.dp),
                        ) {
                            Text("Tạm dừng", color = Color(0xFFF6E7D4), fontSize = 13.sp)
                        }
                    }
                    Spacer(Modifier.height(10.dp))
                    LinearProgressIndicator(
                        progress = { ratio },
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(7.dp)
                            .clip(RoundedCornerShape(4.dp)),
                        color = Color(0xFFE0A96D),
                        trackColor = Color(0x38FFFFFF),
                    )
                }
            }

            is BootstrapActivity.UiState.Paused -> {
                val p = state.lastProgress
                val ratio = if (p != null && p.overallBytesTotal > 0L) {
                    (p.overallBytesDone.toFloat() / p.overallBytesTotal.toFloat()).coerceIn(0f, 1f)
                } else 0f
                Column(
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .fillMaxWidth()
                        .padding(horizontal = 36.dp, vertical = 22.dp),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = "Đã tạm dừng tải xuống (tiến trình đã tải được giữ nguyên)",
                                color = Color(0xFFF6E7D4),
                                fontSize = 14.sp,
                                fontWeight = FontWeight.SemiBold,
                            )
                            if (p != null) {
                                Text(
                                    text = "${String.format(Locale.US, "%.1f%%", ratio * 100f)} · ${formatBytes(p.overallBytesDone)} / ${formatBytes(p.overallBytesTotal)}",
                                    color = Color(0xCCDFC7B0),
                                    fontSize = 12.sp,
                                )
                            }
                        }
                        Spacer(Modifier.width(12.dp))
                        Button(
                            onClick = { onResumeDownload(state.plan) },
                            colors = ButtonDefaults.buttonColors(
                                containerColor = Color(0xFFE0A96D),
                                contentColor = Color(0xFF211108),
                            ),
                            shape = RoundedCornerShape(10.dp),
                        ) {
                            Icon(Icons.Default.PlayArrow, contentDescription = null, modifier = Modifier.size(18.dp))
                            Spacer(Modifier.width(4.dp))
                            Text("Tải tiếp", fontWeight = FontWeight.Bold)
                        }
                    }
                    Spacer(Modifier.height(10.dp))
                    LinearProgressIndicator(
                        progress = { ratio },
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(7.dp)
                            .clip(RoundedCornerShape(4.dp)),
                        color = Color(0xAA886644),
                        trackColor = Color(0x38FFFFFF),
                    )
                }
            }

            is BootstrapActivity.UiState.Error -> {
                Surface(
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .fillMaxWidth()
                        .widthIn(max = 780.dp)
                        .padding(horizontal = 36.dp, vertical = 20.dp),
                    color = Color(0xEB220B12),
                    shape = RoundedCornerShape(16.dp),
                    border = BorderStroke(1.dp, Color(0x99E55A6F)),
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 20.dp, vertical = 16.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = "Không thể tải tài nguyên",
                                color = Color(0xFFFFB4BE),
                                fontSize = 15.sp,
                                fontWeight = FontWeight.Bold,
                            )
                            Spacer(Modifier.height(4.dp))
                            Text(
                                text = state.message,
                                color = Color(0xFFF6E7D4),
                                fontSize = 12.sp,
                            )
                        }
                        Spacer(Modifier.width(12.dp))
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            if (hasLocalReady) {
                                OutlinedButton(onClick = onLaunchOffline) {
                                    Text("Vào game offline", color = Color(0xFFF6E7D4))
                                }
                            }
                            Button(
                                onClick = onRetry,
                                colors = ButtonDefaults.buttonColors(
                                    containerColor = Color(0xFFE0A96D),
                                    contentColor = Color(0xFF211108),
                                ),
                            ) {
                                Icon(Icons.Default.Refresh, contentDescription = null, modifier = Modifier.size(16.dp))
                                Spacer(Modifier.width(4.dp))
                                Text("Thử lại", fontWeight = FontWeight.Bold)
                            }
                        }
                    }
                }
            }
        }
    }
}

private fun formatBytes(bytes: Long): String {
    if (bytes < 1024L) return "$bytes B"
    val kb = bytes / 1024.0
    if (kb < 1024.0) return String.format(Locale.US, "%.1f KB", kb)
    val mb = kb / 1024.0
    if (mb < 1024.0) return String.format(Locale.US, "%.1f MB", mb)
    val gb = mb / 1024.0
    return String.format(Locale.US, "%.2f GB", gb)
}

private fun formatDuration(seconds: Long): String {
    if (seconds < 60L) return "${seconds}s"
    val m = seconds / 60L
    val s = seconds % 60L
    if (m < 60L) return "${m}p ${s}s"
    val h = m / 60L
    return "${h}g ${m % 60L}p"
}
