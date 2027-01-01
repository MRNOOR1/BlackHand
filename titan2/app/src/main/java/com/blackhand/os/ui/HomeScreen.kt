package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.height
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

data class HomeRowItem(
    val id: String,
    val label: String,
    val badge: String = "",
    val badgeHighlight: Boolean = false,
    val danger: Boolean = false,
    val onOpen: () -> Unit,
)

@Composable
fun HomeScreen(
    signalBars: Int,
    connected: Boolean,
    time: String,
    batteryPercent: Int,
    isCharging: Boolean,
    rows: List<HomeRowItem>,
    selectedIndex: Int,
    onSelectRow: (Int) -> Unit,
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
        BhDivider()
        Spacer(modifier = Modifier.height(10.dp))

        rows.forEachIndexed { idx, row ->
            BhListRow(
                label = row.label,
                meta = row.badge,
                metaHighlight = row.badgeHighlight,
                danger = row.danger,
                selected = idx == selectedIndex,
                onClick = {
                    onSelectRow(idx)
                    row.onOpen()
                },
            )
            Spacer(modifier = Modifier.height(4.dp))
        }

        Spacer(modifier = Modifier.weight(1f))
        BhFooter()
    }
}
