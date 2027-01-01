package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

data class BhStatusBarState(
    val windowTag: String,
    val signalBars: Int,
    val connected: Boolean,
    val signalLabel: String,
    val netTrafficLabel: String,
    val time: String,
    val batteryPercent: Int,
    val isCharging: Boolean,
    val locked: Boolean,
)

// 1. STATUS STRIP (tmux bar: "[bh0:tty] 20:58  |  ▂▄▆ CARRIER · NET:0B  |  LK 84%")
@Composable
fun BhStatusStrip(
    state: BhStatusBarState,
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val sig = when {
        !state.connected -> state.signalLabel.ifEmpty { "NO SIM" }
        state.signalBars <= 1 -> "▂▁▁ ${state.signalLabel}".trim()
        state.signalBars == 2 -> "▂▄▁ ${state.signalLabel}".trim()
        else -> "▂▄▆ ${state.signalLabel}".trim()
    }
    val bat = when {
        state.batteryPercent < 0 -> "?%"
        state.isCharging -> "+${state.batteryPercent}%"
        else -> "${state.batteryPercent}%"
    }
    val lockTag = if (state.locked) "LK" else "UN"
    val batColor = if (state.batteryPercent in 0..15) colors.danger else colors.accent

    Box(
        modifier = modifier
            .fillMaxWidth()
            .windowInsetsPadding(WindowInsets.displayCutout)
            .padding(horizontal = 10.dp, vertical = 5.dp),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(5.dp))
                .background(colors.bar)
                .border(1.dp, colors.line, RoundedCornerShape(5.dp))
                .padding(horizontal = 8.dp, vertical = 4.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            BasicText(
                text = "[bh0:${state.windowTag}] ${state.time}",
                style = typo.tmux.copy(color = colors.accent),
                maxLines = 1,
            )
            BasicText(
                text = "$sig · ${state.netTrafficLabel}",
                style = typo.tmux.copy(color = colors.mainText),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.padding(horizontal = 6.dp),
            )
            BasicText(
                text = "$lockTag $bat",
                style = typo.tmux.copy(color = batColor),
                maxLines = 1,
            )
        }
    }
}

// 2. DIVIDER & SECTION RULE
@Composable
fun BhDivider(modifier: Modifier = Modifier) {
    Box(
        modifier = modifier
            .fillMaxWidth()
            .height(1.dp)
            .background(BhTheme.colors.line),
    )
}

@Composable
fun BhSectionRule(
    label: String,
    rightLabel: String = "",
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    Row(
        modifier = modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        BasicText(
            text = "── $label",
            style = typo.section.copy(color = colors.hint),
            maxLines = 1,
        )
        Box(
            modifier = Modifier
                .weight(1f)
                .height(1.dp)
                .background(colors.line),
        )
        if (rightLabel.isNotEmpty()) {
            BasicText(
                text = rightLabel,
                style = typo.meta.copy(color = colors.muted),
                maxLines = 1,
            )
        }
    }
}

// 3. HEADER ("◄ HOME  |  TITLE  |  RIGHT")
@Composable
fun BhHeader(
    title: String,
    subtitle: String = "",
    leftLabel: String = "◄ HOME",
    rightLabel: String = "",
    danger: Boolean = false,
    onLeftClick: (() -> Unit)? = null,
    onRightClick: (() -> Unit)? = null,
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography

    Column(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 10.dp),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(vertical = 5.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            BasicText(
                text = leftLabel,
                style = typo.header.copy(color = colors.hint),
                maxLines = 1,
                modifier = if (onLeftClick != null) Modifier.clickable(onClick = onLeftClick) else Modifier,
            )
            Column(
                horizontalAlignment = Alignment.CenterHorizontally,
                modifier = Modifier
                    .weight(1f)
                    .padding(horizontal = 8.dp),
            ) {
                BasicText(
                    text = title,
                    style = typo.header.copy(color = if (danger) colors.danger else colors.mainText),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                if (subtitle.isNotEmpty()) {
                    BasicText(
                        text = subtitle,
                        style = typo.meta.copy(color = colors.hint),
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }
            BasicText(
                text = rightLabel,
                style = typo.header.copy(color = colors.accent),
                maxLines = 1,
                modifier = if (onRightClick != null && rightLabel.isNotEmpty()) {
                    Modifier.clickable(onClick = onRightClick)
                } else {
                    Modifier
                },
            )
        }
        BhDivider()
    }
}

data class BhTabSpec(
    val label: String,
    val selected: Boolean,
    val onClick: () -> Unit,
)

@Composable
fun BhTabBar(
    tabs: List<BhTabSpec>,
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val shape = RoundedCornerShape(4.dp)

    Row(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 10.dp, vertical = 5.dp),
        horizontalArrangement = Arrangement.spacedBy(5.dp),
    ) {
        tabs.forEach { tab ->
            Box(
                modifier = Modifier
                    .weight(1f)
                    .clip(shape)
                    .background(if (tab.selected) colors.bar else colors.background)
                    .border(1.dp, if (tab.selected) colors.accent else colors.line, shape)
                    .clickable(onClick = tab.onClick)
                    .padding(horizontal = 6.dp, vertical = 5.dp),
                contentAlignment = Alignment.Center,
            ) {
                BasicText(
                    text = tab.label,
                    style = typo.chip.copy(
                        color = if (tab.selected) colors.accent else colors.hint,
                    ),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
    }
}

@Composable
fun BhFilterBar(
    prefix: String,
    query: String,
    placeholder: String,
    countLabel: String = "",
    onClear: (() -> Unit)? = null,
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val shape = RoundedCornerShape(5.dp)

    Row(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 10.dp, vertical = 5.dp)
            .clip(shape)
            .background(colors.bar)
            .border(1.dp, if (query.isNotEmpty()) colors.accent else colors.line, shape)
            .padding(horizontal = 8.dp, vertical = 5.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        BasicText(
            text = prefix,
            style = typo.rowSub.copy(color = colors.accent),
            maxLines = 1,
        )
        Spacer(modifier = Modifier.width(5.dp))
        BasicText(
            text = if (query.isEmpty()) placeholder else "${query}█",
            style = typo.rowSub.copy(
                color = if (query.isEmpty()) colors.muted else colors.mainText,
            ),
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.weight(1f),
        )
        if (countLabel.isNotEmpty()) {
            Spacer(modifier = Modifier.width(6.dp))
            BasicText(
                text = countLabel,
                style = typo.meta.copy(color = colors.hint),
                maxLines = 1,
            )
        }
        if (query.isNotEmpty() && onClear != null) {
            Spacer(modifier = Modifier.width(6.dp))
            BasicText(
                text = "[CLR]",
                style = typo.meta.copy(color = colors.accent),
                maxLines = 1,
                modifier = Modifier.clickable(onClick = onClear),
            )
        }
    }
}

// 4. FOOTER (quick command chips + key hint line)
data class BhChipSpec(
    val label: String,
    val highlight: Boolean = false,
    val onClick: () -> Unit,
)

@Composable
fun BhFooter(
    chips: List<BhChipSpec>,
    keyHint: String = "",
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography

    Column(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 10.dp, vertical = 5.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        if (keyHint.isNotEmpty()) {
            BasicText(
                text = keyHint,
                style = typo.keyHint.copy(color = colors.muted),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.padding(horizontal = 2.dp),
            )
        }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(4.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            chips.forEach { chip ->
                val borderCol = if (chip.highlight) colors.accent else colors.line
                val textCol = if (chip.highlight) colors.accent else colors.hint
                val bgCol = if (chip.highlight) colors.bar else colors.background
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(4.dp))
                        .background(bgCol)
                        .border(1.dp, borderCol, RoundedCornerShape(4.dp))
                        .clickable(onClick = chip.onClick)
                        .padding(horizontal = 6.dp, vertical = 4.dp),
                ) {
                    BasicText(
                        text = chip.label,
                        style = typo.chip.copy(color = textCol),
                        maxLines = 1,
                    )
                }
            }
        }
    }
}

@Composable
fun BhKeyHintBar(
    text: String,
    modifier: Modifier = Modifier,
) {
    BasicText(
        text = text,
        style = BhTheme.typography.keyHint.copy(color = BhTheme.colors.muted),
        maxLines = 1,
        overflow = TextOverflow.Ellipsis,
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 12.dp, vertical = 2.dp),
    )
}

// 5. LIST ROW
@Composable
fun BhListRow(
    title: String,
    subtitle: String = "",
    prefix: String = "",
    prefixAccent: Boolean = false,
    prefixDanger: Boolean = false,
    rightText: String = "",
    rightSubText: String = "",
    selected: Boolean,
    danger: Boolean = false,
    rightHighlight: Boolean = false,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val shape = RoundedCornerShape(5.dp)

    val borderCol = when {
        selected && danger -> colors.danger
        selected -> colors.accent
        danger -> colors.danger
        else -> colors.line
    }
    val bgCol = if (selected) colors.bar else colors.background
    val titleCol = if (danger) colors.danger else colors.mainText
    val rightCol = when {
        danger -> colors.danger
        rightHighlight -> colors.accent
        else -> colors.hint
    }

    Row(
        modifier = modifier
            .fillMaxWidth()
            .clip(shape)
            .background(bgCol)
            .border(1.dp, borderCol, shape)
            .clickable(onClick = onClick)
            .padding(horizontal = 9.dp, vertical = 6.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (prefix.isNotEmpty()) {
            val pColor = when {
                prefixDanger -> colors.danger
                prefixAccent -> colors.accent
                selected -> colors.accent
                else -> colors.hint
            }
            BasicText(
                text = prefix,
                style = typo.rowTitle.copy(color = pColor),
                maxLines = 1,
                modifier = Modifier.padding(end = 7.dp),
            )
        }
        Column(modifier = Modifier.weight(1f)) {
            BasicText(
                text = title,
                style = typo.rowTitle.copy(color = titleCol),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            if (subtitle.isNotEmpty()) {
                Spacer(modifier = Modifier.height(2.dp))
                BasicText(
                    text = subtitle,
                    style = typo.rowSub.copy(color = if (selected) colors.accent else colors.hint),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
        if (rightText.isNotEmpty() || rightSubText.isNotEmpty()) {
            Spacer(modifier = Modifier.width(8.dp))
            Column(horizontalAlignment = Alignment.End) {
                if (rightText.isNotEmpty()) {
                    BasicText(
                        text = rightText,
                        style = typo.rowSub.copy(color = rightCol),
                        maxLines = 1,
                    )
                }
                if (rightSubText.isNotEmpty()) {
                    Spacer(modifier = Modifier.height(1.dp))
                    BasicText(
                        text = rightSubText,
                        style = typo.meta.copy(color = colors.muted),
                        maxLines = 1,
                    )
                }
            }
        }
    }
}

// 6. ACTION BUTTONS
data class BhButtonSpec(
    val label: String,
    val selected: Boolean = false,
    val danger: Boolean = false,
    val onClick: () -> Unit,
)

@Composable
fun BhActionButtons(
    buttons: List<BhButtonSpec>,
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val shape = RoundedCornerShape(5.dp)

    Row(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 10.dp, vertical = 5.dp),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        buttons.forEach { btn ->
            val accentCol = if (btn.danger) colors.danger else colors.accent
            val bg = if (btn.selected) colors.bar else colors.background
            val fg = if (btn.danger) colors.danger else if (btn.selected) colors.accent else colors.mainText
            val borderCol = if (btn.selected || btn.danger) accentCol else colors.line

            Box(
                modifier = Modifier
                    .weight(1f)
                    .heightIn(min = 34.dp)
                    .clip(shape)
                    .background(bg)
                    .border(1.dp, borderCol, shape)
                    .clickable(onClick = btn.onClick)
                    .padding(horizontal = 6.dp, vertical = 7.dp),
                contentAlignment = Alignment.Center,
            ) {
                BasicText(
                    text = btn.label,
                    style = typo.action.copy(color = fg),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
    }
}
