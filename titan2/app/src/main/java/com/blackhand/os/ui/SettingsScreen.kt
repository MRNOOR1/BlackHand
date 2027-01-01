package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.height
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

data class SettingsRowItem(
    val id: String,
    val label: String,
    val meta: String,
    val danger: Boolean = false,
    val onActivate: () -> Unit,
)

@Composable
fun SettingsScreen(
    signalBars: Int,
    connected: Boolean,
    time: String,
    batteryPercent: Int,
    isCharging: Boolean,
    rows: List<SettingsRowItem>,
    selectedIndex: Int,
    onSelectRow: (Int) -> Unit,
    onBack: () -> Unit,
) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(BhTheme.colors.background),
    ) {
        BhStatusStrip(
            signalBars = signalBars,
            connected = connected,
            time = time,
            batteryPercent = batteryPercent,
            isCharging = isCharging,
        )
        BhHeader(title = "SETTINGS")
        Spacer(modifier = Modifier.height(6.dp))

        rows.forEachIndexed { idx, row ->
            if (row.danger && idx > 0 && !rows[idx - 1].danger) {
                Spacer(modifier = Modifier.weight(1f))
                BhDivider()
                Spacer(modifier = Modifier.height(6.dp))
            }
            BhListRow(
                label = row.label,
                meta = row.meta,
                danger = row.danger,
                selected = idx == selectedIndex,
                onClick = {
                    onSelectRow(idx)
                    row.onActivate()
                },
            )
            Spacer(modifier = Modifier.height(2.dp))
        }

        if (rows.none { it.danger }) {
            Spacer(modifier = Modifier.weight(1f))
        }

        BhFooter(
            leftSoftkey = "[Back]",
            rightSoftkey = "[Toggle]",
            onLeftClick = onBack,
            onRightClick = { rows.getOrNull(selectedIndex)?.onActivate?.invoke() },
        )
    }
}
