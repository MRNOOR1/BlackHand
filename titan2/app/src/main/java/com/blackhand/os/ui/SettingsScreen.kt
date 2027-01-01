package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

data class SettingsRowItem(
    val id: String,
    val section: String,
    val title: String,
    val subtitle: String,
    val valueText: String,
    val danger: Boolean = false,
    val highlight: Boolean = true,
    val onActivate: () -> Unit,
)

@Composable
fun SettingsScreen(
    status: BhStatusBarState,
    rows: List<SettingsRowItem>,
    selectedIndex: Int,
    feedbackNote: String,
    onSelectRow: (Int) -> Unit,
    onBack: () -> Unit,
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
            title = "SETTINGS & SYSTEM",
            subtitle = "LIVE DIAGNOSTICS",
            leftLabel = "◄ HOME",
            rightLabel = "TIER 3",
            onLeftClick = onBack,
        )

        LazyColumn(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
                .padding(horizontal = 10.dp, vertical = 6.dp),
            verticalArrangement = Arrangement.spacedBy(5.dp),
        ) {
            itemsIndexed(rows, key = { _, row -> row.id }) { idx, row ->
                val showSection = idx == 0 || rows[idx - 1].section != row.section
                Column(
                    modifier = Modifier.fillMaxWidth(),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    if (showSection) {
                        BhSectionRule(
                            label = row.section,
                            modifier = Modifier.padding(top = if (idx == 0) 0.dp else 4.dp),
                        )
                    }
                    BhListRow(
                        title = row.title,
                        subtitle = row.subtitle,
                        prefix = if (idx == selectedIndex) ">" else " ",
                        prefixAccent = idx == selectedIndex && !row.danger,
                        prefixDanger = row.danger,
                        rightText = row.valueText,
                        rightHighlight = row.highlight && !row.danger,
                        danger = row.danger,
                        selected = idx == selectedIndex,
                        onClick = {
                            onSelectRow(idx)
                            row.onActivate()
                        },
                    )
                }
            }
        }

        if (feedbackNote.isNotEmpty()) {
            BasicText(
                text = feedbackNote,
                style = typo.meta.copy(color = colors.accent),
                modifier = Modifier.padding(horizontal = 12.dp, vertical = 2.dp),
                maxLines = 1,
            )
        }

        BhFooter(
            chips = listOf(
                BhChipSpec("home", onClick = onBack),
            ),
            keyHint = "W/S MOVE · ↵ ACTIVATE · ESC HOME",
        )
    }
}
