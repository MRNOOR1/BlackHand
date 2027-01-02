package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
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
    val veilMode: Boolean = false,
)

/**
 * Root scaffold that renders each theme's canvas and outer perimeter frame
 * (including Classic's concentric CM4 double-line border).
 */
@Composable
fun BhScreenScaffold(
    modifier: Modifier = Modifier,
    content: @Composable ColumnScope.() -> Unit,
) {
    val design = BhTheme.design
    val colors = BhTheme.colors
    val innerPad: Dp = when (design) {
        BhDesignTheme.Classic -> 10.dp
        BhDesignTheme.Tty -> 0.dp
        BhDesignTheme.Monolith -> 4.dp
        BhDesignTheme.Atelier -> 2.dp
    }

    Box(
        modifier = modifier
            .fillMaxSize()
            .background(colors.background),
    ) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(innerPad),
            content = content,
        )

        if (design == BhDesignTheme.Classic) {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(4.dp)
                    .border(1.5.dp, colors.line, RoundedCornerShape(18.dp)),
            )
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(7.5.dp)
                    .border(1.dp, colors.line, RoundedCornerShape(14.5.dp)),
            )
        }
    }
}

private fun cardCornerRadius(design: BhDesignTheme): Dp = when (design) {
    BhDesignTheme.Classic -> 2.dp
    BhDesignTheme.Tty -> 5.dp
    BhDesignTheme.Monolith -> 2.dp
    BhDesignTheme.Atelier -> 8.dp
}

// 1. STATUS STRIP (adapts to Classic / TTY / Monolith / Atelier)
@Composable
fun BhStatusStrip(
    state: BhStatusBarState,
    modifier: Modifier = Modifier,
) {
    val design = BhTheme.design
    val colors = BhTheme.colors
    val typo = BhTheme.typography

    val sigRamp = when {
        !state.connected -> state.signalLabel.ifEmpty { "NO SIM" }
        state.signalBars <= 1 -> "▂▁▁"
        state.signalBars == 2 -> "▂▄▁"
        else -> "▂▄▆"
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
            .windowInsetsPadding(WindowInsets.displayCutout),
    ) {
        when (design) {
            BhDesignTheme.Classic -> {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 8.dp, vertical = 4.dp),
                ) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(bottom = 5.dp),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        BasicText(
                            text = if (state.connected) "$sigRamp ${state.signalLabel}".trim() else state.signalLabel,
                            style = typo.tmux.copy(color = colors.hint),
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.weight(1f),
                        )
                        BasicText(
                            text = state.time,
                            style = typo.classicClock.copy(color = colors.mainText, textAlign = TextAlign.Center),
                            maxLines = 1,
                        )
                        BasicText(
                            text = if (state.veilMode) "VEIL · $bat" else bat,
                            style = typo.tmux.copy(
                                color = if (state.batteryPercent in 0..15) colors.danger else colors.hint,
                                textAlign = TextAlign.End,
                            ),
                            maxLines = 1,
                            modifier = Modifier.weight(1f),
                        )
                    }
                    BhDivider()
                }
            }

            BhDesignTheme.Tty -> {
                val sigWithLabel = if (state.connected) "$sigRamp ${state.signalLabel}".trim() else sigRamp
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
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
                            text = "$sigWithLabel · ${state.netTrafficLabel}",
                            style = typo.tmux.copy(color = colors.mainText),
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.padding(horizontal = 6.dp),
                        )
                        BasicText(
                            text = if (state.veilMode) "V $bat" else "$lockTag $bat",
                            style = typo.tmux.copy(color = batColor),
                            maxLines = 1,
                        )
                    }
                }
            }

            BhDesignTheme.Monolith -> {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp, vertical = 6.dp),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    BasicText(
                        text = state.signalLabel.ifEmpty { "OFFLINE" },
                        style = typo.tmux.copy(color = colors.muted),
                        maxLines = 1,
                    )
                    val right = buildString {
                        if (state.windowTag != "tty") {
                            append(state.time)
                            append(" · ")
                        }
                        if (state.veilMode) append("VEIL · ")
                        append(bat)
                    }
                    BasicText(
                        text = right,
                        style = typo.tmux.copy(
                            color = if (state.batteryPercent in 0..15) colors.danger else colors.muted,
                        ),
                        maxLines = 1,
                    )
                }
            }

            BhDesignTheme.Atelier -> {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 12.dp, vertical = 4.dp),
                ) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(bottom = 6.dp),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Row(
                            verticalAlignment = Alignment.Bottom,
                            horizontalArrangement = Arrangement.spacedBy(2.dp),
                        ) {
                            val heights = listOf(4.dp, 6.dp, 8.dp, 10.dp)
                            val activeBars = if (state.connected) state.signalBars.coerceIn(0, 4) else 0
                            heights.forEachIndexed { idx, h ->
                                Box(
                                    modifier = Modifier
                                        .width(2.5.dp)
                                        .height(h)
                                        .clip(RoundedCornerShape(1.dp))
                                        .background(if (idx < activeBars) colors.mainText else colors.line),
                                )
                            }
                            Spacer(modifier = Modifier.width(5.dp))
                            BasicText(
                                text = state.signalLabel,
                                style = typo.tmux.copy(color = colors.hint),
                                maxLines = 1,
                            )
                        }
                        val rightText = buildString {
                            if (state.veilMode) append("VEIL · ")
                            append(if (state.locked) "LOCK · " else "OPEN · ")
                            append(bat)
                        }
                        BasicText(
                            text = rightText,
                            style = typo.tmux.copy(
                                color = if (state.batteryPercent in 0..15) colors.danger else colors.mainText,
                            ),
                            maxLines = 1,
                        )
                    }
                    BhDivider()
                }
            }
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
    val design = BhTheme.design
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    Row(
        modifier = modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        BasicText(
            text = if (design == BhDesignTheme.Monolith || design == BhDesignTheme.Atelier) label else "── $label",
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
    val design = BhTheme.design
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val shape = RoundedCornerShape(cardCornerRadius(design))
    val solidFill = design == BhDesignTheme.Classic || design == BhDesignTheme.Atelier

    Row(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 10.dp, vertical = 5.dp),
        horizontalArrangement = Arrangement.spacedBy(5.dp),
    ) {
        tabs.forEach { tab ->
            val bg = when {
                tab.selected && solidFill -> colors.selectedBg
                tab.selected -> colors.bar
                design == BhDesignTheme.Atelier -> colors.bar
                else -> colors.background
            }
            val fg = when {
                tab.selected && solidFill -> colors.selectedText
                tab.selected -> colors.accent
                else -> colors.hint
            }
            val borderCol = when {
                tab.selected && solidFill -> colors.selectedBg
                tab.selected -> colors.accent
                else -> colors.line
            }
            Box(
                modifier = Modifier
                    .weight(1f)
                    .clip(shape)
                    .background(bg)
                    .border(1.dp, borderCol, shape)
                    .clickable(onClick = tab.onClick)
                    .padding(horizontal = 6.dp, vertical = 5.dp),
                contentAlignment = Alignment.Center,
            ) {
                BasicText(
                    text = tab.label,
                    style = typo.chip.copy(color = fg),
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
    val design = BhTheme.design
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val shape = RoundedCornerShape(cardCornerRadius(design))

    Row(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 10.dp, vertical = 5.dp)
            .clip(shape)
            .background(if (design == BhDesignTheme.Atelier) colors.surface else colors.bar)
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
    val design = BhTheme.design
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val shape = RoundedCornerShape(cardCornerRadius(design))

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
                        .clip(shape)
                        .background(bgCol)
                        .border(1.dp, borderCol, shape)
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

/** Knurled physical toggle switch used in Atelier 66 Settings. */
@Composable
fun BhMechanicalSwitch(
    checked: Boolean,
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    Box(
        modifier = modifier
            .width(34.dp)
            .height(17.dp)
            .clip(RoundedCornerShape(4.dp))
            .background(colors.switchTrack)
            .border(1.dp, colors.line, RoundedCornerShape(4.dp)),
    ) {
        Box(
            modifier = Modifier
                .align(if (checked) Alignment.CenterEnd else Alignment.CenterStart)
                .padding(horizontal = 2.dp)
                .width(13.dp)
                .height(11.dp)
                .clip(RoundedCornerShape(2.dp))
                .background(if (checked) colors.accent else colors.switchKnobOff),
        )
    }
}

/** Compact color dot used in the Settings theme selector. */
@Composable
fun BhThemeDot(
    theme: BhDesignTheme,
    modifier: Modifier = Modifier,
) {
    Box(
        modifier = modifier
            .size(8.dp)
            .clip(CircleShape)
            .background(BhTheme.previewDot(theme)),
    )
}

// 5. LIST ROW (adapts to Classic inverted bar, TTY wireframe, Monolith left accent, Atelier machined tab)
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
    toggleChecked: Boolean? = null,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val design = BhTheme.design
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val shape = RoundedCornerShape(cardCornerRadius(design))
    val solidSelected = selected && !danger && (design == BhDesignTheme.Classic || design == BhDesignTheme.Atelier)

    if (design == BhDesignTheme.Monolith) {
        Column(
            modifier = modifier
                .fillMaxWidth()
                .clickable(onClick = onClick),
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(if (selected) colors.bar else colors.background)
                    .padding(vertical = 7.dp, horizontal = 6.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Box(
                    modifier = Modifier
                        .width(2.dp)
                        .height(if (subtitle.isNotEmpty()) 26.dp else 16.dp)
                        .background(
                            when {
                                danger -> colors.danger
                                selected -> colors.accent
                                else -> colors.background
                            },
                        ),
                )
                Spacer(modifier = Modifier.width(8.dp))
                Column(modifier = Modifier.weight(1f)) {
                    BasicText(
                        text = title,
                        style = typo.rowTitle.copy(
                            color = when {
                                danger -> colors.danger
                                selected -> colors.mainText
                                else -> colors.hint
                            },
                        ),
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    if (subtitle.isNotEmpty()) {
                        Spacer(modifier = Modifier.height(2.dp))
                        BasicText(
                            text = subtitle,
                            style = typo.rowSub.copy(color = if (selected) colors.accent else colors.muted),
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
                                style = typo.rowSub.copy(
                                    color = when {
                                        danger -> colors.danger
                                        rightHighlight || selected -> colors.accent
                                        else -> colors.muted
                                    },
                                ),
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
            BhDivider()
        }
        return
    }

    val borderCol = when {
        selected && danger -> colors.dangerBorder
        solidSelected -> colors.selectedBg
        selected -> colors.accent
        danger -> colors.dangerBorder
        else -> colors.line
    }
    val bgCol = when {
        solidSelected -> colors.selectedBg
        selected -> colors.bar
        design == BhDesignTheme.Atelier -> colors.bar
        else -> colors.background
    }
    val titleCol = when {
        solidSelected -> colors.selectedText
        danger -> colors.danger
        else -> colors.mainText
    }
    val subCol = when {
        solidSelected -> colors.selectedSub
        selected -> colors.accent
        else -> colors.hint
    }
    val rightCol = when {
        solidSelected -> colors.selectedText
        danger -> colors.danger
        rightHighlight -> colors.accent
        else -> colors.hint
    }
    val rightSubCol = if (solidSelected) colors.selectedSub else colors.muted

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
                solidSelected && design == BhDesignTheme.Atelier -> colors.accent
                solidSelected -> colors.selectedText
                prefixDanger -> colors.danger
                prefixAccent || selected -> colors.accent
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
                    style = typo.rowSub.copy(color = subCol),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
        if (design == BhDesignTheme.Atelier && toggleChecked != null) {
            Spacer(modifier = Modifier.width(8.dp))
            BhMechanicalSwitch(checked = toggleChecked)
        } else if (rightText.isNotEmpty() || rightSubText.isNotEmpty()) {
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
                        style = typo.meta.copy(color = rightSubCol),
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
    val design = BhTheme.design
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val shape = RoundedCornerShape(cardCornerRadius(design))

    Row(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 10.dp, vertical = 5.dp),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        buttons.forEach { btn ->
            val bg = when {
                btn.selected && design == BhDesignTheme.Atelier && !btn.danger -> colors.selectedBg
                btn.selected -> colors.bar
                else -> colors.background
            }
            val fg = when {
                btn.danger -> colors.danger
                btn.selected && design == BhDesignTheme.Atelier -> colors.selectedText
                btn.selected -> colors.affirm
                else -> colors.mainText
            }
            val borderCol = when {
                btn.danger -> colors.dangerBorder
                btn.selected -> colors.affirmBorder
                else -> colors.line
            }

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
