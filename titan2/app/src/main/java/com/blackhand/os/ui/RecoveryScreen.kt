package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.height
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

@Composable
fun RecoveryScreen(
    signalBars: Int,
    connected: Boolean,
    time: String,
    batteryPercent: Int,
    isCharging: Boolean,
    crashTripped: Boolean,
    selectedButton: Int,
    onRearm: () -> Unit,
    onExitToAndroid: () -> Unit,
) {
    val reasonLabel = if (crashTripped) "3 CRASHES IN 60S" else "LOCKDOWN DISARMED"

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
        BhHeader(title = "RECOVERY", meta = "UNLOCKED", danger = crashTripped)
        Spacer(modifier = Modifier.height(6.dp))

        BhListRow(
            label = reasonLabel,
            meta = "SAFE MODE",
            danger = crashTripped,
            selected = false,
            onClick = {},
        )

        Spacer(modifier = Modifier.weight(1f))

        BhActionButtons(
            buttons = listOf(
                BhButtonSpec(
                    label = "RE-ARM",
                    selected = selectedButton == 0,
                    onClick = onRearm,
                ),
                BhButtonSpec(
                    label = "EXIT ANDROID",
                    selected = selectedButton == 1,
                    danger = true,
                    onClick = onExitToAndroid,
                ),
            ),
        )
        BhFooter()
    }
}
