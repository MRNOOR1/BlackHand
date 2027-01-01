package com.blackhand.os.ui

import androidx.compose.foundation.background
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
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

/**
 * The 6 authentic BlackHand TTY pieces (ported from CM4 bh_skin.c):
 *   1. BhStatusStrip   (signal ramp ▂▄▆, centered clock, numeric battery — clears camera cutout)
 *   2. BhDivider       (1 dp inset horizontal rule)
 *   3. BhHeader        (compact uppercase screen title + rule underneath)
 *   4. BhFooter        (rule + BLACKHAND wordmark or [Left] / [Right] TTY softkeys)
 *   5. BhListRow       (compact TTY row with "> " cursor bar when selected, no row borders)
 *   6. BhActionButtons (bracketed TTY [Left] / [Right] action cells)
 */

// 1. STATUS STRIP
@Composable
fun BhStatusStrip(
    signalBars: Int,
    connected: Boolean,
    time: String,
    batteryPercent: Int,
    isCharging: Boolean,
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val ramp = when {
        !connected -> "▁▁▁"
        signalBars <= 0 -> "▁▁▁"
        signalBars == 1 -> "▂▁▁"
        signalBars == 2 -> "▂▄▁"
        else -> "▂▄▆"
    }
    val batteryText = when {
        batteryPercent < 0 -> "?%"
        isCharging -> "+${batteryPercent}%"
        else -> "${batteryPercent}%"
    }
    val batteryColor = if (batteryPercent in 0..15) colors.danger else colors.hint

    Row(
        modifier = modifier
            .fillMaxWidth()
            .windowInsetsPadding(WindowInsets.displayCutout)
            .padding(horizontal = 14.dp, vertical = 6.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        BasicText(
            text = ramp,
            style = typo.status.copy(color = if (connected) colors.accent else colors.hint),
            maxLines = 1,
        )
        BasicText(
            text = time,
            style = typo.status.copy(color = colors.mainText),
            maxLines = 1,
        )
        BasicText(
            text = batteryText,
            style = typo.status.copy(color = batteryColor),
            maxLines = 1,
        )
    }
}

// 2. DIVIDER (inset 1 dp TTY rule, matching bh_divider)
@Composable
fun BhDivider(modifier: Modifier = Modifier) {
    Box(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 14.dp)
            .height(1.dp)
            .background(BhTheme.colors.line),
    )
}

// 3. HEADER (compact title + muted rule underneath, matching bh_header)
@Composable
fun BhHeader(
    title: String,
    meta: String = "",
    danger: Boolean = false,
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography

    Column(modifier = modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 6.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            BasicText(
                text = title,
                style = typo.header.copy(color = if (danger) colors.danger else colors.mainText),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            if (meta.isNotEmpty()) {
                Spacer(modifier = Modifier.width(8.dp))
                BasicText(
                    text = meta,
                    style = typo.rowMeta.copy(color = colors.hint),
                    maxLines = 1,
                )
            }
        }
        BhDivider()
    }
}

// 4. FOOTER (rule + BLACKHAND wordmark or [Softkey] pair, matching bh_footer + ghost_softkeys)
@Composable
fun BhFooter(
    leftSoftkey: String? = null,
    rightSoftkey: String? = null,
    onLeftClick: (() -> Unit)? = null,
    onRightClick: (() -> Unit)? = null,
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography

    Column(modifier = modifier.fillMaxWidth()) {
        BhDivider()
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 8.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            if (leftSoftkey == null && rightSoftkey == null) {
                BasicText(
                    text = "BLACKHAND",
                    style = typo.footer.copy(color = colors.hint),
                    maxLines = 1,
                )
            } else {
                Box(
                    modifier = Modifier
                        .then(if (leftSoftkey != null && onLeftClick != null) Modifier.clickable(onClick = onLeftClick) else Modifier)
                        .padding(vertical = 2.dp),
                ) {
                    BasicText(
                        text = leftSoftkey.orEmpty(),
                        style = typo.footer.copy(color = colors.hint),
                        maxLines = 1,
                    )
                }
                Box(
                    modifier = Modifier
                        .then(if (rightSoftkey != null && onRightClick != null) Modifier.clickable(onClick = onRightClick) else Modifier)
                        .padding(vertical = 2.dp),
                ) {
                    BasicText(
                        text = rightSoftkey.orEmpty(),
                        style = typo.footer.copy(color = colors.accent),
                        maxLines = 1,
                    )
                }
            }
        }
    }
}

// 5. LIST ROW (matching CM4 bh_list_item: "> LABEL" highlighted bar vs "  LABEL" plain)
@Composable
fun BhListRow(
    label: String,
    selected: Boolean,
    onClick: () -> Unit,
    meta: String = "",
    danger: Boolean = false,
    metaHighlight: Boolean = false,
    modifier: Modifier = Modifier,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography

    val selBg = if (danger) colors.danger else colors.accent
    val bg = if (selected) selBg else colors.background
    val fg = if (selected) colors.background else if (danger) colors.danger else colors.mainText
    val metaFg = when {
        selected -> colors.background
        danger -> colors.danger
        metaHighlight -> colors.accent
        else -> colors.hint
    }

    Row(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 10.dp, vertical = 1.dp)
            .heightIn(min = 38.dp)
            .background(bg)
            .clickable(onClick = onClick)
            .padding(horizontal = 8.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        BasicText(
            text = if (selected) "> $label" else "  $label",
            style = typo.rowLabel.copy(color = fg),
            modifier = Modifier.weight(1f),
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
        )
        if (meta.isNotEmpty()) {
            Spacer(modifier = Modifier.width(8.dp))
            BasicText(
                text = meta,
                style = typo.rowMeta.copy(color = metaFg),
                maxLines = 1,
            )
        }
    }
}

// 6. ACTION CELLS (matching CM4 bh_action_cells: bracketed [LABEL] cells)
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

    Row(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 14.dp, vertical = 8.dp),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        buttons.forEach { btn ->
            val accent = if (btn.danger) colors.danger else colors.accent
            val bg = if (btn.selected) accent else colors.background
            val fg = if (btn.selected) colors.background else accent

            Row(
                modifier = Modifier
                    .weight(1f)
                    .heightIn(min = 38.dp)
                    .background(bg)
                    .clickable(onClick = btn.onClick)
                    .padding(horizontal = 8.dp, vertical = 6.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                BasicText(text = "[", style = typo.action.copy(color = fg), maxLines = 1)
                BasicText(
                    text = btn.label,
                    style = typo.action.copy(color = fg),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                BasicText(text = "]", style = typo.action.copy(color = fg), maxLines = 1)
            }
        }
    }
}
