package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

data class PhoneCallRow(
    val id: String,
    val number: String,
    val label: String,
    val detail: String,
    val missed: Boolean,
)

/**
 * Authentic BlackHand TTY Phone screen (modeled on CM4 screen_phone.c):
 *   - Top dial prompt: "TYPE A NUMBER" or "<digits>_"
 *   - RECENT call list underneath (missed calls emphasized)
 *   - Touch keypad toggle optional via "[Keys]"? Kept minimal: physical keyboard types directly,
 *     and tapping digits on the compact single-row dial strip works by touch too.
 */
@Composable
fun PhoneScreen(
    signalBars: Int,
    connected: Boolean,
    signalLabel: String,
    time: String,
    batteryPercent: Int,
    isCharging: Boolean,
    dialNumber: String,
    note: String,
    recentCalls: List<PhoneCallRow>,
    selectedIndex: Int,
    onSelectRecent: (Int) -> Unit,
    onCall: (String) -> Unit,
    onMessageNumber: (String) -> Unit,
    onTypeChar: (Char) -> Unit,
    onBackspace: () -> Unit,
    onBack: () -> Unit,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val targetNumber = dialNumber.ifEmpty { recentCalls.getOrNull(selectedIndex)?.number.orEmpty() }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(colors.background),
    ) {
        BhStatusStrip(
            signalBars = signalBars,
            connected = connected,
            time = time,
            batteryPercent = batteryPercent,
            isCharging = isCharging,
        )
        BhHeader(title = "PHONE", meta = signalLabel)

        // Dial line (exact CM4 TTY prompt: "TYPE A NUMBER" or "<digits>_")
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 10.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            BasicText(
                text = if (dialNumber.isNotEmpty()) "${dialNumber}_" else "TYPE A NUMBER",
                style = typo.header.copy(
                    color = if (dialNumber.isNotEmpty()) colors.mainText else colors.hint,
                ),
                maxLines = 1,
            )
            if (dialNumber.isNotEmpty()) {
                BasicText(
                    text = "[DEL]",
                    style = typo.rowMeta.copy(color = colors.hint),
                    modifier = Modifier.clickable(onClick = onBackspace),
                    maxLines = 1,
                )
            }
        }

        if (note.isNotEmpty()) {
            BasicText(
                text = note,
                style = typo.rowMeta.copy(color = colors.danger),
                modifier = Modifier.padding(horizontal = 14.dp, vertical = 2.dp),
                maxLines = 1,
            )
        }

        // Compact single-line touch dial strip (keeps touch usable without an OS soft keyboard)
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 10.dp, vertical = 4.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            listOf('1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '+', '*').forEach { ch ->
                BasicText(
                    text = ch.toString(),
                    style = typo.rowMeta.copy(color = colors.hint),
                    modifier = Modifier
                        .clickable { onTypeChar(ch) }
                        .padding(horizontal = 5.dp, vertical = 4.dp),
                )
            }
        }

        BhDivider()
        Spacer(modifier = Modifier.height(6.dp))

        BasicText(
            text = if (recentCalls.isEmpty()) "NO RECENT CALLS" else "RECENT",
            style = typo.rowMeta.copy(color = colors.hint),
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 4.dp),
            maxLines = 1,
        )

        LazyColumn(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth(),
        ) {
            itemsIndexed(recentCalls, key = { _, item -> item.id }) { idx, call ->
                BhListRow(
                    label = call.label,
                    meta = call.detail,
                    danger = call.missed,
                    selected = dialNumber.isEmpty() && idx == selectedIndex,
                    onClick = {
                        onSelectRecent(idx)
                        onCall(call.number)
                    },
                )
            }
        }

        if (targetNumber.isNotEmpty()) {
            BhActionButtons(
                buttons = listOf(
                    BhButtonSpec(
                        label = "CALL",
                        selected = true,
                        onClick = { onCall(targetNumber) },
                    ),
                    BhButtonSpec(
                        label = "MESSAGE",
                        onClick = { onMessageNumber(targetNumber) },
                    ),
                ),
            )
        }

        BhFooter(
            leftSoftkey = "[Back]",
            rightSoftkey = if (targetNumber.isNotEmpty()) "[Call]" else null,
            onLeftClick = onBack,
            onRightClick = { if (targetNumber.isNotEmpty()) onCall(targetNumber) },
        )
    }
}
