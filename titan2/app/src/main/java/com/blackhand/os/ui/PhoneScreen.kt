package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

enum class PhoneTab {
    Keypad,
    Recent,
}

data class PhoneCallRow(
    val id: String,
    val number: String,
    val label: String,
    val prefix: String,
    val detail: String,
    val timeLabel: String,
    val missed: Boolean,
)

private data class DialKeySpec(
    val digit: Char,
    val letters: String,
)

@Composable
fun PhoneScreen(
    status: BhStatusBarState,
    tab: PhoneTab,
    dialNumber: String,
    matchedContactLabel: String,
    note: String,
    recentCalls: List<PhoneCallRow>,
    missedTotal: Int,
    contactsCount: Int,
    selectedIndex: Int,
    onSelectTab: (PhoneTab) -> Unit,
    onOpenContacts: () -> Unit,
    onSelectRecent: (Int) -> Unit,
    onCall: (String) -> Unit,
    onMessageNumber: (String) -> Unit,
    onTypeChar: (Char) -> Unit,
    onBackspace: () -> Unit,
    onClear: () -> Unit,
    onBack: () -> Unit,
) {
    val design = BhTheme.design
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val cardShape = RoundedCornerShape(
        when (design) {
            BhDesignTheme.Classic, BhDesignTheme.Monolith -> 2.dp
            BhDesignTheme.Tty -> 5.dp
            BhDesignTheme.Atelier -> 8.dp
        },
    )
    val selectedCall = recentCalls.getOrNull(selectedIndex)
    val targetNumber = if (tab == PhoneTab.Keypad) {
        dialNumber.ifEmpty { selectedCall?.number.orEmpty() }
    } else {
        selectedCall?.number.orEmpty()
    }
    val keyRows = listOf(
        listOf(DialKeySpec('1', "∞"), DialKeySpec('2', "ABC"), DialKeySpec('3', "DEF")),
        listOf(DialKeySpec('4', "GHI"), DialKeySpec('5', "JKL"), DialKeySpec('6', "MNO")),
        listOf(DialKeySpec('7', "PQRS"), DialKeySpec('8', "TUV"), DialKeySpec('9', "WXYZ")),
        listOf(DialKeySpec('*', ","), DialKeySpec('0', "+"), DialKeySpec('#', ";")),
    )

    BhScreenScaffold {
        BhStatusStrip(state = status)
        BhHeader(
            title = if (tab == PhoneTab.Recent) "RECENT CALLS" else "PHONE DIALER",
            subtitle = if (tab == PhoneTab.Recent) {
                "${recentCalls.size} CALLS · $missedTotal MISSED"
            } else {
                ""
            },
            leftLabel = "◄ HOME",
            rightLabel = if (tab == PhoneTab.Keypad && dialNumber.isNotEmpty()) "CLR" else "DIR ▸",
            onLeftClick = onBack,
            onRightClick = if (tab == PhoneTab.Keypad && dialNumber.isNotEmpty()) onClear else onOpenContacts,
        )

        BhTabBar(
            tabs = listOf(
                BhTabSpec("KEYPAD", selected = tab == PhoneTab.Keypad) { onSelectTab(PhoneTab.Keypad) },
                BhTabSpec("RECENT (${recentCalls.size})", selected = tab == PhoneTab.Recent) { onSelectTab(PhoneTab.Recent) },
                BhTabSpec("DIR ($contactsCount)", selected = false, onClick = onOpenContacts),
            ),
        )

        if (tab == PhoneTab.Keypad) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 10.dp)
                    .clip(cardShape)
                    .background(if (design == BhDesignTheme.Atelier) colors.surface else colors.bar)
                    .border(1.dp, if (dialNumber.isNotEmpty()) colors.accent else colors.line, cardShape)
                    .padding(horizontal = 10.dp, vertical = 8.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                BasicText(
                    text = if (dialNumber.isNotEmpty()) "${dialNumber}█" else "ENTER NUMBER",
                    style = typo.dialDisplay.copy(
                        color = if (dialNumber.isNotEmpty()) colors.mainText else colors.muted,
                        textAlign = TextAlign.Center,
                    ),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                Spacer(modifier = Modifier.height(2.dp))
                val sub = when {
                    note.isNotEmpty() -> note
                    matchedContactLabel.isNotEmpty() -> "→ $matchedContactLabel"
                    dialNumber.isEmpty() && selectedCall != null -> "LAST: ${selectedCall.label} (${selectedCall.number})"
                    else -> "DIRECT DIAL · PRESS ENTER TO CALL"
                }
                BasicText(
                    text = sub,
                    style = typo.meta.copy(
                        color = when {
                            note.isNotEmpty() -> colors.danger
                            matchedContactLabel.isNotEmpty() -> colors.accent
                            else -> colors.hint
                        },
                        textAlign = TextAlign.Center,
                    ),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }

            Column(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxWidth()
                    .padding(horizontal = 10.dp, vertical = 6.dp),
                verticalArrangement = Arrangement.spacedBy(5.dp, Alignment.CenterVertically),
            ) {
                keyRows.forEach { row ->
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(5.dp),
                    ) {
                        row.forEach { key ->
                            Column(
                                modifier = Modifier
                                    .weight(1f)
                                    .height(38.dp)
                                    .clip(cardShape)
                                    .background(colors.bar)
                                    .border(1.dp, colors.line, cardShape)
                                    .clickable { onTypeChar(key.digit) },
                                horizontalAlignment = Alignment.CenterHorizontally,
                                verticalArrangement = Arrangement.Center,
                            ) {
                                BasicText(
                                    text = key.digit.toString(),
                                    style = typo.dialKey.copy(color = colors.mainText),
                                    maxLines = 1,
                                )
                                BasicText(
                                    text = key.letters,
                                    style = typo.dialSub.copy(color = colors.hint),
                                    maxLines = 1,
                                )
                            }
                        }
                    }
                }
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(5.dp),
                ) {
                    Box(
                        modifier = Modifier
                            .weight(1f)
                            .height(28.dp)
                            .clip(cardShape)
                            .border(1.dp, colors.line, cardShape)
                            .clickable { onTypeChar('+') },
                        contentAlignment = Alignment.Center,
                    ) {
                        BasicText(text = "+ INTL", style = typo.chip.copy(color = colors.hint), maxLines = 1)
                    }
                    Box(
                        modifier = Modifier
                            .weight(1f)
                            .height(28.dp)
                            .clip(cardShape)
                            .border(1.dp, colors.line, cardShape)
                            .clickable(onClick = onBackspace),
                        contentAlignment = Alignment.Center,
                    ) {
                        BasicText(text = "⌫ DEL", style = typo.chip.copy(color = colors.mainText), maxLines = 1)
                    }
                    Box(
                        modifier = Modifier
                            .weight(1f)
                            .height(28.dp)
                            .clip(cardShape)
                            .border(1.dp, colors.line, cardShape)
                            .clickable(onClick = onClear),
                        contentAlignment = Alignment.Center,
                    ) {
                        BasicText(text = "CLR ALL", style = typo.chip.copy(color = colors.hint), maxLines = 1)
                    }
                }
            }

            BhKeyHintBar("0-9 + * # DIAL · ⌫ DEL · ↵ CALL · TAB RECENT · ESC HOME")
        } else {
            LazyColumn(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxWidth()
                    .padding(horizontal = 10.dp, vertical = 4.dp),
                verticalArrangement = Arrangement.spacedBy(5.dp),
            ) {
                if (recentCalls.isEmpty()) {
                    item(key = "empty") {
                        BasicText(
                            text = "NO RECENT CALLS ON DEVICE",
                            style = typo.rowSub.copy(color = colors.hint),
                            modifier = Modifier.padding(8.dp),
                        )
                    }
                } else {
                    itemsIndexed(recentCalls, key = { _, item -> item.id }) { idx, call ->
                        val isSelected = idx == selectedIndex
                        BhListRow(
                            title = call.label,
                            subtitle = if (call.label == call.number) call.detail else call.number,
                            prefix = call.prefix,
                            prefixAccent = !call.missed && call.prefix == "↙",
                            prefixDanger = call.missed,
                            rightText = call.detail,
                            rightSubText = call.timeLabel,
                            danger = call.missed,
                            rightHighlight = !call.missed,
                            selected = isSelected,
                            onClick = {
                                if (isSelected) {
                                    onCall(call.number)
                                } else {
                                    onSelectRecent(idx)
                                }
                            },
                        )
                    }
                }
            }

            BhKeyHintBar("W/S SELECT · ↵ CALL · TAP AGAIN CALLS · TAB KEYPAD · ESC HOME")
        }

        BhActionButtons(
            buttons = listOf(
                BhButtonSpec(
                    label = if (targetNumber.isNotEmpty()) "↵ CALL" else "CALL",
                    selected = targetNumber.isNotEmpty(),
                    onClick = { if (targetNumber.isNotEmpty()) onCall(targetNumber) },
                ),
                BhButtonSpec(
                    label = "SMS",
                    onClick = { if (targetNumber.isNotEmpty()) onMessageNumber(targetNumber) },
                ),
                BhButtonSpec(
                    label = if (tab == PhoneTab.Recent) "KEYPAD" else "RECENT",
                    onClick = {
                        onSelectTab(if (tab == PhoneTab.Recent) PhoneTab.Keypad else PhoneTab.Recent)
                    },
                ),
            ),
        )
    }
}
