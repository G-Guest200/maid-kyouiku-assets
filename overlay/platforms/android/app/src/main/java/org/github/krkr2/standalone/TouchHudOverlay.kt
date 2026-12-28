package org.github.krkr2.standalone

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.waitForUpOrCancellation
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.defaultMinSize
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Info
import androidx.compose.material.icons.filled.Menu
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive

// Verified Maid Kyouiku virtual keybindings from Override.tjs & uimain.tjs.
private const val VK_DELETE = 0x2E
private const val VK_F2_SAVE = 0x71
private const val VK_F3_LOAD = 0x72
private const val VK_F5_BACKLOG = 0x74
private const val VK_F6_AUTO = 0x75
private const val VK_F7_SKIP = 0x76
private const val VK_F8_OPTION = 0x77
private const val VK_F9_VREPLAY = 0x78
private const val VK_F10_TITLE = 0x79
private const val VK_F11_QSAVE = 0x7A
private const val VK_F12_QLOAD = 0x7B

// Bitmask returned by global.__TouchUiGetState()
private const val HUD_STATE_AUTO = 1
private const val HUD_STATE_SKIP = 2
private const val HUD_STATE_HISTORY = 4

private val HudSurface = Color(0xD6180B12)
private val HudSurfaceCompact = Color(0xA6180B12)
private val HudBorder = Color(0x80E0A96D)
private val HudGold = Color(0xFFE0A96D)
private val HudText = Color(0xFFF6E7D4)
private val HudSubText = Color(0xCCDFC7B0)
private val HudActiveFill = Color(0xFFE0A96D)
private val HudActiveText = Color(0xFF211108)
private val HudAccentFill = Color(0xE6C84B68)
private val HudBtnIdle = Color(0x66301624)

@Composable
fun TouchHudOverlay(
    onRightClick: () -> Unit,
    onKeyTap: (Int) -> Unit,
    onCtrlHeldChanged: (Boolean) -> Unit,
    onTjsAction: (String) -> Unit,
    readHudState: () -> Int,
) {
    var expanded by remember { mutableStateOf(false) }
    var showTips by remember { mutableStateOf(false) }
    var ctrlHeld by remember { mutableStateOf(false) }
    var hudState by remember { mutableIntStateOf(0) }

    // Always release synthetic Ctrl if HUD collapses or leaves composition.
    DisposableEffect(expanded) {
        onDispose {
            if (ctrlHeld) {
                ctrlHeld = false
                onCtrlHeldChanged(false)
            }
        }
    }

    // Poll lightweight atomic engine bitmask only while expanded or active indicator needed.
    LaunchedEffect(expanded) {
        while (isActive) {
            hudState = readHudState()
            delay(if (expanded) 250L else 600L)
        }
    }

    val autoOn = (hudState and HUD_STATE_AUTO) != 0
    val skipOn = (hudState and HUD_STATE_SKIP) != 0
    val logOn = (hudState and HUD_STATE_HISTORY) != 0

    Column(
        modifier = Modifier.padding(top = 10.dp, end = 14.dp),
        horizontalAlignment = Alignment.End,
    ) {
        if (!expanded) {
            Surface(
                onClick = { expanded = true },
                color = if (autoOn || skipOn) Color(0xCC2A121C) else HudSurfaceCompact,
                shape = RoundedCornerShape(22.dp),
                border = BorderStroke(1.dp, if (autoOn || skipOn) HudGold else HudBorder),
            ) {
                Row(
                    modifier = Modifier
                        .defaultMinSize(minHeight = 40.dp)
                        .padding(horizontal = 12.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Icon(
                        imageVector = Icons.Default.Menu,
                        contentDescription = "Mở thanh điều khiển cảm ứng",
                        tint = HudGold,
                        modifier = Modifier.size(18.dp),
                    )
                    val badge = when {
                        skipOn -> "SKIP"
                        autoOn -> "AUTO"
                        else -> "Menu"
                    }
                    Text(
                        text = badge,
                        color = if (autoOn || skipOn) HudGold else HudText,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                    )
                }
            }
        } else {
            Surface(
                color = HudSurface,
                shape = RoundedCornerShape(14.dp),
                border = BorderStroke(1.dp, HudBorder),
            ) {
                Column(
                    modifier = Modifier.padding(horizontal = 8.dp, vertical = 8.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                    horizontalAlignment = Alignment.End,
                ) {
                    // Row 1: Dialogue & reading controls
                    Row(
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        HudChip(
                            label = "Auto",
                            active = autoOn,
                            onClick = { onKeyTap(VK_F6_AUTO) },
                        )
                        HudChip(
                            label = "Skip",
                            active = skipOn,
                            onClick = { onKeyTap(VK_F7_SKIP) },
                        )
                        HudHoldChip(
                            label = "Giữ Tua",
                            held = ctrlHeld,
                            onHeldChanged = { down ->
                                if (ctrlHeld != down) {
                                    ctrlHeld = down
                                    onCtrlHeldChanged(down)
                                }
                            },
                        )
                        HudChip(
                            label = "Lịch sử",
                            active = logOn,
                            onClick = { onKeyTap(VK_F5_BACKLOG) },
                        )
                        HudChip(
                            label = "Nghe lại",
                            onClick = { onKeyTap(VK_F9_VREPLAY) },
                        )
                        HudChip(
                            label = "Ẩn thoại",
                            onClick = { onKeyTap(VK_DELETE) },
                        )
                        HudIconChip(
                            onClick = {
                                showTips = false
                                expanded = false
                            },
                            contentDescription = "Thu gọn thanh điều khiển",
                        ) {
                            Icon(
                                imageVector = Icons.Default.Close,
                                contentDescription = null,
                                tint = HudGold,
                                modifier = Modifier.size(18.dp),
                            )
                        }
                    }

                    // Row 2: Save/Load, Option, Navigation, Help
                    Row(
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        HudChip(
                            label = "L.Nhanh",
                            onClick = { onKeyTap(VK_F11_QSAVE) },
                        )
                        HudChip(
                            label = "T.Nhanh",
                            onClick = { onKeyTap(VK_F12_QLOAD) },
                        )
                        HudChip(
                            label = "Lưu",
                            onClick = { onKeyTap(VK_F2_SAVE) },
                        )
                        HudChip(
                            label = "Tải",
                            onClick = { onKeyTap(VK_F3_LOAD) },
                        )
                        HudChip(
                            label = "Cài đặt",
                            onClick = { onKeyTap(VK_F8_OPTION) },
                        )
                        HudChip(
                            label = "Tiêu đề",
                            onClick = { onKeyTap(VK_F10_TITLE) },
                        )
                        HudChip(
                            label = "Quay lại",
                            accent = true,
                            onClick = onRightClick,
                        )
                        HudIconChip(
                            active = showTips,
                            onClick = { showTips = !showTips },
                            contentDescription = "Hướng dẫn cử chỉ cảm ứng",
                        ) {
                            Icon(
                                imageVector = Icons.Default.Info,
                                contentDescription = null,
                                tint = if (showTips) HudActiveText else HudGold,
                                modifier = Modifier.size(18.dp),
                            )
                        }
                    }
                }
            }

            AnimatedVisibility(
                visible = showTips,
                enter = fadeIn(),
                exit = fadeOut(),
            ) {
                Surface(
                    modifier = Modifier.padding(top = 6.dp),
                    color = HudSurface,
                    shape = RoundedCornerShape(12.dp),
                    border = BorderStroke(1.dp, HudBorder),
                ) {
                    Column(
                        modifier = Modifier.padding(horizontal = 12.dp, vertical = 9.dp),
                        verticalArrangement = Arrangement.spacedBy(3.dp),
                    ) {
                        Text(
                            text = "Cử chỉ cảm ứng",
                            color = HudGold,
                            fontSize = 12.sp,
                            fontWeight = FontWeight.Bold,
                        )
                        Text(
                            text = "• Chạm 2 ngón / nút Back: Chuột phải (ẩn thoại / đóng menu)",
                            color = HudText,
                            fontSize = 11.sp,
                        )
                        Text(
                            text = "• Vuốt xuống (1 hoặc 2 ngón): Mở & cuộn Lịch sử thoại",
                            color = HudText,
                            fontSize = 11.sp,
                        )
                        Text(
                            text = "• Thanh kéo Cài đặt: Chạm hoặc kéo trực tiếp bất kỳ đâu",
                            color = HudSubText,
                            fontSize = 11.sp,
                        )
                        Spacer(Modifier.height(2.dp))
                        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                            HudChip(
                                label = "Lựa chọn trước",
                                onClick = { onTjsAction("prev") },
                            )
                            HudChip(
                                label = "Lựa chọn sau",
                                onClick = { onTjsAction("next") },
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun HudChip(
    label: String,
    active: Boolean = false,
    accent: Boolean = false,
    onClick: () -> Unit,
) {
    val bg = when {
        active -> HudActiveFill
        accent -> HudAccentFill
        else -> HudBtnIdle
    }
    val fg = when {
        active -> HudActiveText
        else -> HudText
    }
    TextButton(
        onClick = onClick,
        modifier = Modifier.defaultMinSize(minWidth = 44.dp, minHeight = 38.dp),
        shape = RoundedCornerShape(10.dp),
        colors = ButtonDefaults.textButtonColors(
            containerColor = bg,
            contentColor = fg,
        ),
        border = BorderStroke(
            width = 1.dp,
            color = if (active || accent) HudGold else Color(0x4DE0A96D),
        ),
        contentPadding = PaddingValues(horizontal = 9.dp, vertical = 5.dp),
    ) {
        Text(
            text = label,
            fontSize = 11.5.sp,
            fontWeight = if (active || accent) FontWeight.Bold else FontWeight.Medium,
            maxLines = 1,
            overflow = TextOverflow.Clip,
        )
    }
}

@Composable
private fun HudHoldChip(
    label: String,
    held: Boolean,
    onHeldChanged: (Boolean) -> Unit,
) {
    val shape = RoundedCornerShape(10.dp)
    Box(
        modifier = Modifier
            .defaultMinSize(minWidth = 54.dp, minHeight = 38.dp)
            .clip(shape)
            .background(if (held) HudAccentFill else HudBtnIdle)
            .border(
                width = 1.dp,
                color = if (held) HudGold else Color(0x4DE0A96D),
                shape = shape,
            )
            .pointerInput(Unit) {
                awaitEachGesture {
                    awaitFirstDown(requireUnconsumed = false)
                    onHeldChanged(true)
                    try {
                        waitForUpOrCancellation()
                    } finally {
                        onHeldChanged(false)
                    }
                }
            }
            .padding(horizontal = 9.dp, vertical = 5.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            text = label,
            color = HudText,
            fontSize = 11.5.sp,
            fontWeight = if (held) FontWeight.Bold else FontWeight.Medium,
            maxLines = 1,
        )
    }
}

@Composable
private fun HudIconChip(
    active: Boolean = false,
    onClick: () -> Unit,
    contentDescription: String,
    content: @Composable () -> Unit,
) {
    Surface(
        onClick = onClick,
        color = if (active) HudActiveFill else HudBtnIdle,
        shape = RoundedCornerShape(10.dp),
        border = BorderStroke(1.dp, if (active) HudGold else Color(0x4DE0A96D)),
    ) {
        Box(
            modifier = Modifier.size(width = 38.dp, height = 38.dp),
            contentAlignment = Alignment.Center,
        ) {
            content()
        }
    }
}
