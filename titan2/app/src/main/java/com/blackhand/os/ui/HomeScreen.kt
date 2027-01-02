package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

data class HomeTelemetry(
    val dateText: String,
    val secondOfMinute: Int,
    val deviceOwner: Boolean,
    val lockTask: Boolean,
    val missedCalls: Int,
    val totalRecentCalls: Int,
    val unreadSms: Int,
    val totalSmsThreads: Int,
    val contactsCount: Int,
    val permsGranted: Int,
    val permsTotal: Int,
    val alertLine: String,
)

data class HomeMenuEntry(
    val id: String,
    val number: Int,
    val classicLabel: String,
    val monolithLabel: String,
    val badgeCount: Int,
    val onOpen: () -> Unit,
)

enum class TtyLineStyle {
    Cmd,
    Accent,
    Dim,
    Muted,
    White,
    Danger,
}

data class TtyLine(
    val id: Long,
    val text: String,
    val style: TtyLineStyle,
)

@Composable
fun HomeScreen(
    status: BhStatusBarState,
    telemetry: HomeTelemetry,
    menuItems: List<HomeMenuEntry>,
    selectedMenuIndex: Int,
    onSelectMenuIndex: (Int) -> Unit,
    onLockWhite: () -> Unit,
    ttyLines: List<TtyLine>,
    promptInput: String,
    chips: List<BhChipSpec>,
) {
    when (BhTheme.design) {
        BhDesignTheme.Classic -> ClassicHomeScreen(
            status = status,
            telemetry = telemetry,
            menuItems = menuItems,
            selectedIndex = selectedMenuIndex,
            onSelectIndex = onSelectMenuIndex,
            onLockWhite = onLockWhite,
        )
        BhDesignTheme.Tty -> TtyHomeScreen(
            status = status,
            telemetry = telemetry,
            ttyLines = ttyLines,
            promptInput = promptInput,
            chips = chips,
        )
        BhDesignTheme.Monolith -> MonolithHomeScreen(
            status = status,
            telemetry = telemetry,
            menuItems = menuItems,
            selectedIndex = selectedMenuIndex,
            onSelectIndex = onSelectMenuIndex,
            onLockWhite = onLockWhite,
        )
        BhDesignTheme.Atelier -> AtelierHomeScreen(
            status = status,
            telemetry = telemetry,
            menuItems = menuItems,
            selectedIndex = selectedMenuIndex,
            onSelectIndex = onSelectMenuIndex,
            onLockWhite = onLockWhite,
        )
    }
}

// =====================================================================
// 01 · BLACKHAND CLASSIC (CM4 double-line border + Amber Ledger menu)
// =====================================================================
@Composable
private fun ClassicHomeScreen(
    status: BhStatusBarState,
    telemetry: HomeTelemetry,
    menuItems: List<HomeMenuEntry>,
    selectedIndex: Int,
    onSelectIndex: (Int) -> Unit,
    onLockWhite: () -> Unit,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography

    BhScreenScaffold {
        BhStatusStrip(state = status)

        Column(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
                .padding(horizontal = 8.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterVertically),
        ) {
            menuItems.forEachIndexed { idx, item ->
                val sel = idx == selectedIndex
                val bg = if (sel) colors.selectedBg else colors.background
                val fg = if (sel) colors.selectedText else colors.hint
                val rightCol = if (sel) colors.selectedSub else colors.muted
                val rightText = if (item.badgeCount > 0) "[${item.badgeCount}]" else item.number.toString()

                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(2.dp))
                        .background(bg)
                        .clickable {
                            if (sel) item.onOpen() else onSelectIndex(idx)
                        }
                        .padding(horizontal = 12.dp, vertical = 10.dp),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    BasicText(
                        text = "${if (sel) ">" else " "} ${item.classicLabel}",
                        style = typo.classicMenu.copy(color = fg),
                        maxLines = 1,
                    )
                    BasicText(
                        text = rightText,
                        style = typo.rowSub.copy(color = rightCol),
                        maxLines = 1,
                    )
                }
            }
        }

        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 8.dp, vertical = 4.dp),
        ) {
            BhDivider()
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(top = 7.dp, bottom = 2.dp, start = 4.dp, end = 4.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                BasicText(
                    text = "BLACKHAND",
                    style = typo.section.copy(color = colors.muted),
                    maxLines = 1,
                )
                BasicText(
                    text = if (telemetry.deviceOwner) "[0] WHITE" else telemetry.dateText,
                    style = typo.section.copy(color = colors.hint),
                    maxLines = 1,
                    modifier = if (telemetry.deviceOwner) Modifier.clickable(onClick = onLockWhite) else Modifier,
                )
            }
        }
    }
}

// =====================================================================
// 02 · BLACKHAND TTY (Real interactive terminal OS)
// =====================================================================
@Composable
private fun TtyHomeScreen(
    status: BhStatusBarState,
    telemetry: HomeTelemetry,
    ttyLines: List<TtyLine>,
    promptInput: String,
    chips: List<BhChipSpec>,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val listState = rememberLazyListState()

    LaunchedEffect(ttyLines.size) {
        if (ttyLines.isNotEmpty()) {
            listState.scrollToItem(ttyLines.lastIndex)
        }
    }

    BhScreenScaffold {
        BhStatusStrip(state = status)

        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 10.dp)
                .clip(RoundedCornerShape(5.dp))
                .background(colors.bar)
                .border(1.dp, colors.line, RoundedCornerShape(5.dp))
                .padding(horizontal = 9.dp, vertical = 6.dp),
            verticalArrangement = Arrangement.spacedBy(3.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                BasicText(
                    text = "BLACKHAND OS // TIER 3",
                    style = typo.section.copy(color = colors.accent),
                    maxLines = 1,
                )
                val posture = buildString {
                    append(telemetry.dateText)
                    append(" · ")
                    append(if (telemetry.deviceOwner) "DO:ON" else "DO:OFF")
                    append(" · ")
                    append(if (telemetry.lockTask) "LOCK:ON" else "LOCK:OFF")
                }
                BasicText(
                    text = posture,
                    style = typo.meta.copy(color = colors.mainText),
                    maxLines = 1,
                )
            }

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                val callsColor = if (telemetry.missedCalls > 0) colors.danger else colors.hint
                val smsColor = if (telemetry.unreadSms > 0) colors.accent else colors.hint
                val permColor = if (telemetry.permsGranted < telemetry.permsTotal) colors.danger else colors.hint

                BasicText(
                    text = "TEL:${telemetry.missedCalls}m/${telemetry.totalRecentCalls}",
                    style = typo.meta.copy(color = callsColor),
                    maxLines = 1,
                )
                BasicText(
                    text = "SMS:${telemetry.unreadSms}u/${telemetry.totalSmsThreads}",
                    style = typo.meta.copy(color = smsColor),
                    maxLines = 1,
                )
                BasicText(
                    text = "DIR:${telemetry.contactsCount}",
                    style = typo.meta.copy(color = colors.hint),
                    maxLines = 1,
                )
                BasicText(
                    text = "PERM:${telemetry.permsGranted}/${telemetry.permsTotal}",
                    style = typo.meta.copy(color = permColor),
                    maxLines = 1,
                )
            }

            if (telemetry.alertLine.isNotEmpty()) {
                BasicText(
                    text = telemetry.alertLine,
                    style = typo.meta.copy(color = colors.accent),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }

        Spacer(modifier = Modifier.height(4.dp))

        LazyColumn(
            state = listState,
            verticalArrangement = Arrangement.spacedBy(2.dp, Alignment.Bottom),
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 2.dp),
        ) {
            items(ttyLines, key = { it.id }) { line ->
                val textStyle = when (line.style) {
                    TtyLineStyle.Cmd -> typo.logCmd.copy(color = colors.accent)
                    TtyLineStyle.Accent -> typo.log.copy(color = colors.accent)
                    TtyLineStyle.White -> typo.log.copy(color = colors.mainText)
                    TtyLineStyle.Dim -> typo.log.copy(color = colors.hint)
                    TtyLineStyle.Muted -> typo.log.copy(color = colors.muted)
                    TtyLineStyle.Danger -> typo.logCmd.copy(color = colors.danger)
                }
                BasicText(
                    text = line.text,
                    style = textStyle,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        }

        BhDivider(modifier = Modifier.padding(horizontal = 10.dp))

        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            BasicText(
                text = "bh@titan:~$",
                style = typo.prompt.copy(color = colors.accent),
                maxLines = 1,
            )
            Spacer(modifier = Modifier.width(6.dp))
            if (promptInput.isEmpty()) {
                BasicText(
                    text = "█",
                    style = typo.prompt.copy(color = colors.accent),
                    maxLines = 1,
                )
                Spacer(modifier = Modifier.width(5.dp))
                BasicText(
                    text = "type cmd, 1-5, or \"help\"",
                    style = typo.rowSub.copy(color = colors.muted),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f),
                )
            } else {
                BasicText(
                    text = "${promptInput}█",
                    style = typo.prompt.copy(color = colors.mainText),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f),
                )
            }
        }

        BhFooter(
            chips = chips,
            keyHint = "↑↓ HIST · TAB COMPLETE · ENTER RUN · ESC CLR",
        )
    }
}

// =====================================================================
// 03 · SILENT MONOLITH (Pure #000000 OLED architectural void)
// =====================================================================
@Composable
private fun MonolithHomeScreen(
    status: BhStatusBarState,
    telemetry: HomeTelemetry,
    menuItems: List<HomeMenuEntry>,
    selectedIndex: Int,
    onSelectIndex: (Int) -> Unit,
    onLockWhite: () -> Unit,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val parts = status.time.split(":")
    val hourStr = parts.getOrElse(0) { "00" }
    val minStr = parts.getOrElse(1) { "00" }
    val progress = ((telemetry.secondOfMinute.coerceIn(0, 59) + 1) / 60f).coerceIn(0.02f, 1f)

    BhScreenScaffold {
        BhStatusStrip(state = status)

        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 18.dp, vertical = 14.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                BasicText(
                    text = hourStr,
                    style = typo.monolithHour.copy(color = colors.mainText),
                    maxLines = 1,
                )
                BasicText(
                    text = ":",
                    style = typo.monolithSep.copy(color = colors.hint),
                    maxLines = 1,
                    modifier = Modifier.padding(horizontal = 3.dp, vertical = 0.dp),
                )
                BasicText(
                    text = minStr,
                    style = typo.monolithMinute.copy(color = colors.accent),
                    maxLines = 1,
                )
            }

            Spacer(modifier = Modifier.height(8.dp))

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                BasicText(
                    text = telemetry.dateText,
                    style = typo.meta.copy(color = colors.muted),
                    maxLines = 1,
                )
                BasicText(
                    text = status.netTrafficLabel,
                    style = typo.meta.copy(color = colors.muted),
                    maxLines = 1,
                )
            }
        }

        // Living hairline seconds horizon
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 18.dp)
                .height(2.dp),
            contentAlignment = Alignment.CenterStart,
        ) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(1.dp)
                    .background(colors.line),
            )
            Box(
                modifier = Modifier
                    .fillMaxWidth(progress)
                    .height(2.dp)
                    .background(colors.accent),
            )
        }

        Column(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
                .padding(horizontal = 18.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(5.dp, Alignment.CenterVertically),
        ) {
            menuItems.forEachIndexed { idx, item ->
                val sel = idx == selectedIndex
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clickable {
                            if (sel) item.onOpen() else onSelectIndex(idx)
                        }
                        .padding(vertical = 7.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Box(
                        modifier = Modifier
                            .width(2.dp)
                            .height(20.dp)
                            .background(if (sel) colors.accent else colors.background),
                    )
                    Spacer(modifier = Modifier.width(12.dp))
                    BasicText(
                        text = item.monolithLabel,
                        style = (if (sel) typo.monolithMenuSel else typo.monolithMenu).copy(
                            color = if (sel) colors.mainText else colors.muted,
                        ),
                        maxLines = 1,
                        modifier = Modifier.weight(1f),
                    )
                    if (item.badgeCount > 0) {
                        BasicText(
                            text = item.badgeCount.toString(),
                            style = typo.rowSub.copy(color = colors.accent),
                            maxLines = 1,
                        )
                    }
                }
            }
        }

        if (telemetry.deviceOwner) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 18.dp, vertical = 6.dp),
                horizontalArrangement = Arrangement.End,
            ) {
                BasicText(
                    text = "0 · HAND WHITE",
                    style = typo.keyHint.copy(color = colors.muted),
                    modifier = Modifier.clickable(onClick = onLockWhite),
                )
            }
        }
    }
}

// =====================================================================
// 04 · ATELIER 66 MINIMAL (Braun / Leica recessed dial + machined tabs)
// =====================================================================
@Composable
private fun AtelierHomeScreen(
    status: BhStatusBarState,
    telemetry: HomeTelemetry,
    menuItems: List<HomeMenuEntry>,
    selectedIndex: Int,
    onSelectIndex: (Int) -> Unit,
    onLockWhite: () -> Unit,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val tickCount = 28
    val activeTick = ((telemetry.secondOfMinute.coerceIn(0, 59) * tickCount) / 60).coerceIn(0, tickCount - 1)

    BhScreenScaffold {
        BhStatusStrip(state = status)

        // Recessed mechanical timepiece dial
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 10.dp)
                .clip(RoundedCornerShape(12.dp))
                .background(colors.surface)
                .border(1.dp, colors.line, RoundedCornerShape(12.dp))
                .padding(horizontal = 14.dp, vertical = 12.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.Bottom,
            ) {
                BasicText(
                    text = status.time,
                    style = typo.atelierTime.copy(color = colors.mainText),
                    maxLines = 1,
                )
                Column(horizontalAlignment = Alignment.End) {
                    BasicText(
                        text = telemetry.dateText,
                        style = typo.meta.copy(color = colors.hint, textAlign = TextAlign.End),
                        maxLines = 1,
                    )
                    Spacer(modifier = Modifier.height(3.dp))
                    BasicText(
                        text = if (status.netTrafficLabel == "NET:0B") "AIRGAP · 0B" else status.netTrafficLabel,
                        style = typo.section.copy(color = colors.accent, textAlign = TextAlign.End),
                        maxLines = 1,
                    )
                }
            }

            Spacer(modifier = Modifier.height(10.dp))
            BhDivider()
            Spacer(modifier = Modifier.height(7.dp))

            // 28-tick precision seconds scale
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(10.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.Bottom,
            ) {
                for (i in 0 until tickCount) {
                    val isOn = i == activeTick
                    val isMaj = i % 7 == 0
                    val tickHeight = when {
                        isOn -> 10.dp
                        isMaj -> 8.dp
                        else -> 5.dp
                    }
                    val tickColor = when {
                        isOn -> colors.accent
                        isMaj -> colors.hint
                        else -> colors.line
                    }
                    Box(
                        modifier = Modifier
                            .width(2.dp)
                            .height(tickHeight)
                            .clip(RoundedCornerShape(1.dp))
                            .background(tickColor),
                    )
                }
            }
        }

        // Machined index tabs
        Column(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 4.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterVertically),
        ) {
            menuItems.forEachIndexed { idx, item ->
                val sel = idx == selectedIndex
                val shape = RoundedCornerShape(8.dp)
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(shape)
                        .background(if (sel) colors.selectedBg else colors.bar)
                        .border(1.dp, if (sel) colors.selectedBg else colors.line, shape)
                        .clickable {
                            if (sel) item.onOpen() else onSelectIndex(idx)
                        }
                        .padding(horizontal = 12.dp, vertical = 9.dp),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        BasicText(
                            text = "0${item.number}",
                            style = typo.rowSub.copy(color = if (sel) colors.accent else colors.muted),
                            maxLines = 1,
                        )
                        Spacer(modifier = Modifier.width(10.dp))
                        BasicText(
                            text = item.classicLabel,
                            style = typo.atelierTab.copy(
                                color = if (sel) colors.selectedText else colors.hint,
                            ),
                            maxLines = 1,
                        )
                    }
                    if (item.badgeCount > 0) {
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(99.dp))
                                .background(colors.badgeBg)
                                .padding(horizontal = 6.dp, vertical = 1.dp),
                        ) {
                            BasicText(
                                text = item.badgeCount.toString(),
                                style = typo.meta.copy(color = colors.badgeText),
                                maxLines = 1,
                            )
                        }
                    }
                }
            }
        }

        if (telemetry.deviceOwner) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 14.dp, vertical = 6.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                BasicText(
                    text = "ATELIER 66 // INSTRUMENT",
                    style = typo.keyHint.copy(color = colors.muted),
                    maxLines = 1,
                )
                BasicText(
                    text = "[0] LOCK",
                    style = typo.keyHint.copy(color = colors.accent),
                    maxLines = 1,
                    modifier = Modifier.clickable(onClick = onLockWhite),
                )
            }
        }
    }
}
