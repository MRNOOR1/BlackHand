package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

data class SettingsRowItem(
    val id: String,
    val section: String,
    val title: String,
    val subtitle: String,
    val valueText: String,
    val danger: Boolean = false,
    val highlight: Boolean = true,
    val toggleChecked: Boolean? = null,
    val onActivate: () -> Unit,
)

@Composable
fun SettingsScreen(
    status: BhStatusBarState,
    activeTheme: BhDesignTheme,
    rows: List<SettingsRowItem>,
    selectedIndex: Int,
    feedbackNote: String,
    onSelectTheme: (BhDesignTheme) -> Unit,
    onSelectRow: (Int) -> Unit,
    onBack: () -> Unit,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography

    BhScreenScaffold {
        BhStatusStrip(state = status)
        BhHeader(
            title = "SETTINGS & SYSTEM",
            subtitle = "${activeTheme.code} · ${activeTheme.shortName}",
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
            item(key = "theme_picker_grid") {
                Column(
                    modifier = Modifier.fillMaxWidth(),
                    verticalArrangement = Arrangement.spacedBy(5.dp),
                ) {
                    BhSectionRule(
                        label = "INTERFACE THEME",
                        rightLabel = activeTheme.shortName,
                    )
                    val themeRows = BhDesignTheme.entries.chunked(2)
                    themeRows.forEach { pair ->
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(5.dp),
                        ) {
                            pair.forEach { theme ->
                                val active = theme == activeTheme
                                val shape = RoundedCornerShape(
                                    when (activeTheme) {
                                        BhDesignTheme.Classic, BhDesignTheme.Monolith -> 2.dp
                                        BhDesignTheme.Tty -> 5.dp
                                        BhDesignTheme.Atelier -> 8.dp
                                    },
                                )
                                val solidSel = active && (activeTheme == BhDesignTheme.Classic || activeTheme == BhDesignTheme.Atelier)
                                val bg = when {
                                    solidSel -> colors.selectedBg
                                    active -> colors.bar
                                    activeTheme == BhDesignTheme.Atelier -> colors.bar
                                    else -> colors.background
                                }
                                val borderCol = when {
                                    solidSel -> colors.selectedBg
                                    active -> colors.accent
                                    else -> colors.line
                                }
                                val titleCol = when {
                                    solidSel -> colors.selectedText
                                    active -> colors.mainText
                                    else -> colors.hint
                                }
                                val subCol = when {
                                    solidSel -> colors.selectedSub
                                    active -> colors.accent
                                    else -> colors.muted
                                }

                                Column(
                                    modifier = Modifier
                                        .weight(1f)
                                        .clip(shape)
                                        .background(bg)
                                        .border(1.dp, borderCol, shape)
                                        .clickable { onSelectTheme(theme) }
                                        .padding(horizontal = 8.dp, vertical = 7.dp),
                                ) {
                                    Row(
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                                    ) {
                                        BhThemeDot(theme = theme)
                                        BasicText(
                                            text = "${theme.code} ${theme.shortName}",
                                            style = typo.rowTitle.copy(color = titleCol),
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis,
                                        )
                                    }
                                    Spacer(modifier = Modifier.height(2.dp))
                                    BasicText(
                                        text = theme.tagline,
                                        style = typo.meta.copy(color = subCol),
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis,
                                    )
                                }
                            }
                        }
                    }
                    Spacer(modifier = Modifier.height(2.dp))
                }
            }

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
                        toggleChecked = row.toggleChecked,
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
                overflow = TextOverflow.Ellipsis,
            )
        }

        BhFooter(
            chips = listOf(
                BhChipSpec("home", onClick = onBack),
                BhChipSpec("next theme", highlight = true) { onSelectTheme(activeTheme.next()) },
            ),
            keyHint = "W/S MOVE · ↵ ACTIVATE · ←→ THEME · ESC HOME",
        )
    }
}
