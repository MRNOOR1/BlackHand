package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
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
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

enum class MessagesViewMode {
    List,
    Thread,
    To,
    Compose,
}

data class MessageThreadRow(
    val threadId: Long,
    val address: String,
    val label: String,
    val preview: String,
    val rightText: String,
    val rightSubText: String,
    val hasUnread: Boolean,
    val hasDraft: Boolean,
)

data class ThreadMessageRow(
    val id: String,
    val body: String,
    val mine: Boolean,
    val timeLabel: String,
    val dayLabel: String,
)

data class ContactPickerRow(
    val name: String,
    val number: String,
)

@Composable
fun MessagesScreen(
    status: BhStatusBarState,
    mode: MessagesViewMode,
    filterQuery: String,
    threads: List<MessageThreadRow>,
    unreadTotal: Int,
    selectedListIndex: Int,
    activeAddress: String,
    activeTitle: String,
    activeDraftPreview: String,
    threadMessages: List<ThreadMessageRow>,
    threadScrollOffset: Int,
    toInput: String,
    contacts: List<ContactPickerRow>,
    selectedContactIndex: Int,
    draftText: String,
    note: String,
    onClearFilter: () -> Unit,
    onClearTo: () -> Unit,
    onClearDraft: () -> Unit,
    onOpenNewMessage: () -> Unit,
    onSelectListIndex: (Int) -> Unit,
    onOpenThread: (MessageThreadRow) -> Unit,
    onCallAddress: (String) -> Unit,
    onPickRecipient: (String) -> Unit,
    onOpenCompose: () -> Unit,
    onSendDraft: () -> Unit,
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

    BhScreenScaffold {
        BhStatusStrip(state = status)

        when (mode) {
            MessagesViewMode.List -> {
                val filteredThreads = if (filterQuery.isBlank()) {
                    threads
                } else {
                    threads.filter {
                        it.label.contains(filterQuery, ignoreCase = true) ||
                            it.address.contains(filterQuery, ignoreCase = true) ||
                            it.preview.contains(filterQuery, ignoreCase = true)
                    }
                }
                val selectedThread = filteredThreads.getOrNull(selectedListIndex)

                BhHeader(
                    title = "SMS INBOX",
                    subtitle = "${threads.size} THREADS · $unreadTotal UNREAD",
                    leftLabel = "◄ HOME",
                    rightLabel = "+ NEW",
                    onLeftClick = onBack,
                    onRightClick = onOpenNewMessage,
                )

                BhFilterBar(
                    prefix = "filter:",
                    query = filterQuery,
                    placeholder = "type name, number, or message...",
                    countLabel = "${filteredThreads.size}/${threads.size}",
                    onClear = onClearFilter,
                )

                LazyColumn(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                        .padding(horizontal = 10.dp, vertical = 4.dp),
                    verticalArrangement = Arrangement.spacedBy(5.dp),
                ) {
                    if (filteredThreads.isEmpty()) {
                        item(key = "empty") {
                            BasicText(
                                text = if (filterQuery.isNotEmpty()) {
                                    "NO MATCHES FOR \"$filterQuery\""
                                } else {
                                    "INBOX EMPTY — TAP + NEW TO START A THREAD"
                                },
                                style = typo.rowSub.copy(color = colors.hint),
                                modifier = Modifier.padding(8.dp),
                            )
                        }
                    } else {
                        itemsIndexed(
                            filteredThreads,
                            key = { idx, item -> "${item.threadId}_${item.address}_$idx" },
                        ) { idx, thread ->
                            val isSelected = idx == selectedListIndex
                            val prefix = when {
                                thread.hasUnread -> "●"
                                thread.hasDraft -> "*"
                                isSelected -> ">"
                                else -> " "
                            }
                            BhListRow(
                                title = thread.label,
                                subtitle = thread.preview,
                                prefix = prefix,
                                prefixAccent = thread.hasUnread || thread.hasDraft || isSelected,
                                rightText = thread.rightText,
                                rightSubText = thread.rightSubText,
                                rightHighlight = thread.hasUnread || thread.hasDraft,
                                selected = isSelected,
                                onClick = {
                                    onSelectListIndex(idx)
                                    onOpenThread(thread)
                                },
                            )
                        }
                    }
                }

                BhFooter(
                    chips = buildList {
                        add(BhChipSpec("home", onClick = onBack))
                        add(BhChipSpec("+ new", highlight = true, onClick = onOpenNewMessage))
                        if (selectedThread != null) {
                            add(BhChipSpec("open") { onOpenThread(selectedThread) })
                            add(BhChipSpec("call") { onCallAddress(selectedThread.address) })
                        }
                    },
                    keyHint = "TYPE FILTER · ↑↓ SELECT · ↵ OPEN · ESC HOME",
                )
            }

            MessagesViewMode.Thread -> {
                val title = activeTitle.ifEmpty { activeAddress }
                val sub = buildString {
                    if (activeTitle.isNotEmpty() && activeTitle != activeAddress) {
                        append(activeAddress)
                        append(" · ")
                    }
                    append("${threadMessages.size} MSG")
                }

                BhHeader(
                    title = title,
                    subtitle = sub,
                    leftLabel = "◄ SMS",
                    rightLabel = "CALL",
                    onLeftClick = onBack,
                    onRightClick = { if (activeAddress.isNotEmpty()) onCallAddress(activeAddress) },
                )

                val listState = rememberLazyListState()
                val targetIndex = (threadMessages.size - 1 - threadScrollOffset).coerceAtLeast(0)
                LaunchedEffect(threadMessages.size, threadScrollOffset) {
                    if (threadMessages.isNotEmpty()) {
                        listState.scrollToItem(targetIndex)
                    }
                }

                LazyColumn(
                    state = listState,
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                        .padding(horizontal = 10.dp, vertical = 6.dp),
                    verticalArrangement = Arrangement.spacedBy(7.dp),
                ) {
                    if (threadMessages.isEmpty()) {
                        item(key = "empty_thread") {
                            BasicText(
                                text = "NO MESSAGES YET — PRESS REPLY TO START",
                                style = typo.rowSub.copy(color = colors.hint),
                                modifier = Modifier.padding(vertical = 10.dp, horizontal = 4.dp),
                            )
                        }
                    } else {
                        itemsIndexed(threadMessages, key = { _, m -> m.id }) { idx, msg ->
                            val showDay = idx == 0 || threadMessages[idx - 1].dayLabel != msg.dayLabel
                            Column(modifier = Modifier.fillMaxWidth()) {
                                if (showDay) {
                                    BhSectionRule(
                                        label = msg.dayLabel,
                                        modifier = Modifier.padding(bottom = 5.dp),
                                    )
                                }
                                val senderTag = if (msg.mine) "YOU" else title.take(14).uppercase()
                                Column(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .padding(
                                            start = if (msg.mine) 20.dp else 0.dp,
                                            end = if (msg.mine) 0.dp else 16.dp,
                                        )
                                        .clip(cardShape)
                                        .background(if (msg.mine) colors.bar else colors.background)
                                        .border(
                                            1.dp,
                                            if (msg.mine) colors.accent else colors.line,
                                            cardShape,
                                        )
                                        .padding(horizontal = 8.dp, vertical = 5.dp),
                                ) {
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        horizontalArrangement = Arrangement.SpaceBetween,
                                    ) {
                                        BasicText(
                                            text = if (msg.mine) "> $senderTag" else senderTag,
                                            style = typo.meta.copy(
                                                color = if (msg.mine) colors.accent else colors.hint,
                                            ),
                                            maxLines = 1,
                                        )
                                        BasicText(
                                            text = msg.timeLabel,
                                            style = typo.meta.copy(color = colors.muted),
                                            maxLines = 1,
                                        )
                                    }
                                    Spacer(modifier = Modifier.height(2.dp))
                                    BasicText(
                                        text = msg.body,
                                        style = typo.log.copy(
                                            color = if (msg.mine) colors.accent else colors.mainText,
                                        ),
                                        modifier = Modifier.fillMaxWidth(),
                                    )
                                }
                            }
                        }
                    }
                }

                if (activeDraftPreview.isNotEmpty()) {
                    BasicText(
                        text = "[DRAFT] \"$activeDraftPreview\" — PRESS REPLY TO RESUME",
                        style = typo.meta.copy(color = colors.accent),
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.padding(horizontal = 12.dp, vertical = 2.dp),
                    )
                }

                if (note.isNotEmpty()) {
                    BasicText(
                        text = note,
                        style = typo.rowSub.copy(color = colors.accent),
                        modifier = Modifier.padding(horizontal = 12.dp, vertical = 2.dp),
                        maxLines = 1,
                    )
                }

                BhKeyHintBar("W/S SCROLL · ↵ REPLY · ESC INBOX")

                BhActionButtons(
                    buttons = listOf(
                        BhButtonSpec("BACK", onClick = onBack),
                        BhButtonSpec("CALL", onClick = { if (activeAddress.isNotEmpty()) onCallAddress(activeAddress) }),
                        BhButtonSpec("↵ REPLY", selected = true, onClick = onOpenCompose),
                    ),
                )
            }

            MessagesViewMode.To -> {
                val filteredContacts = if (toInput.isBlank()) {
                    contacts
                } else {
                    contacts.filter {
                        it.name.contains(toInput, ignoreCase = true) ||
                            it.number.contains(toInput, ignoreCase = true)
                    }
                }

                BhHeader(
                    title = "NEW MESSAGE",
                    subtitle = "SELECT CONTACT OR ENTER NUMBER",
                    leftLabel = "◄ SMS",
                    rightLabel = "OPEN ↵",
                    onLeftClick = onBack,
                    onRightClick = {
                        val chosen = filteredContacts.getOrNull(selectedContactIndex)?.number
                            ?: toInput.trim()
                        if (chosen.isNotEmpty()) onPickRecipient(chosen)
                    },
                )

                BhFilterBar(
                    prefix = "to:",
                    query = toInput,
                    placeholder = "type name or phone number...",
                    countLabel = "${filteredContacts.size} MATCH",
                    onClear = onClearTo,
                )

                if (note.isNotEmpty()) {
                    BasicText(
                        text = note,
                        style = typo.rowSub.copy(color = colors.danger),
                        modifier = Modifier.padding(horizontal = 12.dp, vertical = 2.dp),
                        maxLines = 1,
                    )
                }

                LazyColumn(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                        .padding(horizontal = 10.dp, vertical = 4.dp),
                    verticalArrangement = Arrangement.spacedBy(5.dp),
                ) {
                    if (filteredContacts.isEmpty()) {
                        item(key = "direct_num") {
                            if (toInput.trim().isNotEmpty()) {
                                BhListRow(
                                    title = "MESSAGE ${toInput.trim()}",
                                    subtitle = "Direct number (not in contacts)",
                                    prefix = ">",
                                    prefixAccent = true,
                                    rightText = "↵ OPEN",
                                    rightHighlight = true,
                                    selected = true,
                                    onClick = { onPickRecipient(toInput.trim()) },
                                )
                            } else {
                                BasicText(
                                    text = "NO CONTACTS — TYPE A NUMBER AND PRESS ENTER",
                                    style = typo.rowSub.copy(color = colors.hint),
                                    modifier = Modifier.padding(8.dp),
                                )
                            }
                        }
                    } else {
                        itemsIndexed(
                            filteredContacts,
                            key = { idx, c -> "${c.name}_${c.number}_$idx" },
                        ) { idx, c ->
                            BhListRow(
                                title = c.name,
                                subtitle = c.number,
                                prefix = if (idx == selectedContactIndex) ">" else " ",
                                prefixAccent = idx == selectedContactIndex,
                                rightText = "↵ OPEN",
                                rightHighlight = idx == selectedContactIndex,
                                selected = idx == selectedContactIndex,
                                onClick = { onPickRecipient(c.number) },
                            )
                        }
                    }
                }

                BhKeyHintBar("TYPE NAME/NUM · ↑↓ SELECT · ↵ OPEN · ESC BACK")
            }

            MessagesViewMode.Compose -> {
                val len = draftText.length
                val segments = when {
                    len == 0 -> 0
                    len <= 160 -> 1
                    else -> ((len - 1) / 153) + 1
                }
                val segCap = if (segments <= 1) 160 else segments * 153
                val lastIncoming = threadMessages.lastOrNull { !it.mine } ?: threadMessages.lastOrNull()
                val promptPrefix = if (design == BhDesignTheme.Tty) "bh@sms:~$ " else "> "

                BhHeader(
                    title = "TO: ${activeTitle.ifEmpty { activeAddress }}",
                    subtitle = if (activeTitle.isNotEmpty() && activeTitle != activeAddress) activeAddress else "",
                    leftLabel = "◄ BACK",
                    rightLabel = "$len/$segCap · ${segments}SMS",
                    onLeftClick = onBack,
                )

                if (lastIncoming != null) {
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 10.dp, vertical = 5.dp)
                            .clip(cardShape)
                            .border(1.dp, colors.line, cardShape)
                            .padding(horizontal = 8.dp, vertical = 4.dp),
                    ) {
                        BasicText(
                            text = "LAST (${lastIncoming.timeLabel}): ${lastIncoming.body}",
                            style = typo.meta.copy(color = colors.hint),
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }

                Box(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                        .padding(horizontal = 10.dp, vertical = 4.dp)
                        .clip(cardShape)
                        .background(if (design == BhDesignTheme.Atelier) colors.surface else colors.bar)
                        .border(1.dp, colors.accent, cardShape)
                        .padding(10.dp),
                ) {
                    BasicText(
                        text = if (draftText.isEmpty()) {
                            "${promptPrefix}█"
                        } else {
                            "${promptPrefix}${draftText}█"
                        },
                        style = typo.log.copy(color = colors.mainText),
                        modifier = Modifier.fillMaxWidth(),
                    )
                }

                BasicText(
                    text = note.ifEmpty { "↵ NEWLINE · ALT+↵ SEND · ESC SAVES DRAFT" },
                    style = typo.meta.copy(color = if (note.isNotEmpty()) colors.danger else colors.hint),
                    modifier = Modifier.padding(horizontal = 12.dp, vertical = 2.dp),
                    maxLines = 1,
                )

                BhActionButtons(
                    buttons = listOf(
                        BhButtonSpec("SAVE & BACK", onClick = onBack),
                        BhButtonSpec("CLEAR", onClick = onClearDraft),
                        BhButtonSpec("ALT+↵ SEND", selected = draftText.isNotBlank(), onClick = onSendDraft),
                    ),
                )
            }
        }
    }
}
