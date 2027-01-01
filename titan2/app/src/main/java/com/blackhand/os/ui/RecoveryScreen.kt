package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.unit.dp

@Composable
fun RecoveryScreen(
    status: BhStatusBarState,
    crashTripped: Boolean,
    selectedButton: Int,
    onRearm: () -> Unit,
    onExitToAndroid: () -> Unit,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(colors.background),
    ) {
        BhStatusStrip(state = status)
        BhHeader(
            title = "RECOVERY MODE",
            subtitle = if (crashTripped) "BOOT GUARD TRIPPED" else "LOCKDOWN DISARMED",
            leftLabel = "BOOT GUARD",
            rightLabel = "SAFE",
            danger = true,
        )

        Column(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 14.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(5.dp))
                    .background(colors.bar)
                    .border(1.dp, colors.danger, RoundedCornerShape(5.dp))
                    .padding(10.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                BasicText(
                    text = if (crashTripped) {
                        "[!] RAPID CRASH LOOP DETECTED (3x)"
                    } else {
                        "[!] LOCKDOWN CURRENTLY DISARMED"
                    },
                    style = typo.rowTitle.copy(color = colors.danger),
                )
                BasicText(
                    text = if (crashTripped) {
                        "Lockdown was automatically paused to keep the device recoverable. Inspect logs via ADB or re-arm BlackHand OS below."
                    } else {
                        "Lock Task Mode is inactive. Re-arm to return to BlackHand TTY, or exit cleanly to stock Android."
                    },
                    style = typo.log.copy(color = colors.mainText),
                )
            }
            Spacer(modifier = Modifier.height(2.dp))
            BasicText(
                text = "W/S SELECT · ↵ CONFIRM",
                style = typo.meta.copy(color = colors.hint),
            )
        }

        BhActionButtons(
            buttons = listOf(
                BhButtonSpec(
                    label = "↵ RE-ARM OS",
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
    }
}
