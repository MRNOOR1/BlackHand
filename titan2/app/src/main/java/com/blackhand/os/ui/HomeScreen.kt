package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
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
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

data class HomeTelemetry(
    val dateText: String,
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

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(colors.background),
    ) {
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
