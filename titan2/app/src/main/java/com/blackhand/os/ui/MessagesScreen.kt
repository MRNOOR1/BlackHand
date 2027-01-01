package com.blackhand.os.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.Modifier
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
    val hasUnread: Boolean,
)

data class ThreadMessageRow(
    val id: String,
    val body: String,
    val mine: Boolean,
)

data class ContactPickerRow(
    val name: String,
    val number: String,
)

/**
 * Authentic BlackHand TTY Messages screen (modeled on CM4 screen_messages.c):
 *   - LIST:    "> NEW MESSAGE" + conversation threads, 1-line muted preview at bottom
 *   - THREAD:  newest at bottom; incoming left-aligned white, outgoing indented muted green
 *   - TO:      "TO: <typed>_" prompt + filtered contact list
 *   - COMPOSE: "<draft>_" TTY text box with char count; Alt+Enter sends, Back saves draft
 */
@Composable
fun MessagesScreen(
    signalBars: Int,
    connected: Boolean,
    time: String,
    batteryPercent: Int,
    isCharging: Boolean,
    mode: MessagesViewMode,
    filterQuery: String,
    threads: List<MessageThreadRow>,
    selectedListIndex: Int,
    activeAddress: String,
    activeTitle: String,
    threadMessages: List<ThreadMessageRow>,
    threadScrollOffset: Int,
    toInput: String,
    contacts: List<ContactPickerRow>,
    selectedContactIndex: Int,
    draftText: String,
    note: String,
    onOpenNewMessage: () -> Unit,
    onOpenThread: (MessageThreadRow) -> Unit,
    onPickRecipient: (String) -> Unit,
    onOpenCompose: () -> Unit,
    onSendDraft: () -> Unit,
    onBack: () -> Unit,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography

    val headerTitle = when (mode) {
        MessagesViewMode.List -> "MESSAGES"
        MessagesViewMode.To -> "NEW MESSAGE"
        MessagesViewMode.Thread -> activeTitle.ifEmpty { activeAddress }
        MessagesViewMode.Compose -> activeTitle.ifEmpty { activeAddress }
    }
    val headerMeta = when (mode) {
        MessagesViewMode.List -> if (filterQuery.isNotEmpty()) "/$filterQuery" else ""
        MessagesViewMode.Compose -> "${draftText.length}"
        else -> ""
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(colors.background),
    ) {
        BhStatusStrip(
            signalBars = signalBars,
            connected = connected,
            time = time,
            batteryPercent = batteryPercent,
            isCharging = isCharging,
        )
        BhHeader(title = headerTitle, meta = headerMeta)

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
                val selectedThread = if (selectedListIndex > 0) {
                    filteredThreads.getOrNull(selectedListIndex - 1)
                } else {
                    null
                }

                LazyColumn(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                        .padding(top = 4.dp),
                ) {
                    item(key = "new_msg") {
                        BhListRow(
                            label = "NEW MESSAGE",
                            meta = "+",
                            metaHighlight = true,
                            selected = selectedListIndex == 0,
                            onClick = onOpenNewMessage,
                        )
                    }
                    if (filteredThreads.isEmpty()) {
                        item(key = "empty") {
                            BasicText(
                                text = if (filterQuery.isNotEmpty()) "NO MATCHES" else "NO MESSAGES",
                                style = typo.rowMeta.copy(color = colors.hint),
                                modifier = Modifier.padding(horizontal = 18.dp, vertical = 12.dp),
                            )
                        }
                    } else {
                        itemsIndexed(
                            filteredThreads,
                            key = { idx, item -> "${item.threadId}_${item.address}_$idx" },
                        ) { idx, thread ->
                            BhListRow(
                                label = thread.label,
                                meta = thread.rightText,
                                metaHighlight = thread.hasUnread,
                                selected = selectedListIndex == idx + 1,
                                onClick = { onOpenThread(thread) },
                            )
                        }
                    }
                }

                if (selectedThread != null && selectedThread.preview.isNotEmpty()) {
                    BasicText(
                        text = selectedThread.preview,
                        style = typo.rowMeta.copy(color = colors.hint),
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 14.dp, vertical = 4.dp),
                    )
                }

                BhFooter(
                    leftSoftkey = "[Back]",
                    rightSoftkey = "[Open]",
                    onLeftClick = onBack,
                    onRightClick = {
                        if (selectedListIndex == 0) {
                            onOpenNewMessage()
                        } else {
                            selectedThread?.let(onOpenThread)
                        }
                    },
                )
            }

            MessagesViewMode.Thread -> {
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
                        .padding(horizontal = 14.dp, vertical = 6.dp),
                ) {
                    if (threadMessages.isEmpty()) {
                        item(key = "empty_thread") {
                            BasicText(
                                text = "NO MESSAGES YET",
                                style = typo.rowMeta.copy(color = colors.hint),
                                modifier = Modifier.padding(vertical = 10.dp),
                            )
                        }
                    } else {
                        items(threadMessages, key = { it.id }) { msg ->
                            BasicText(
                                text = msg.body,
                                style = typo.body.copy(
                                    color = if (msg.mine) colors.hint else colors.mainText,
                                ),
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .padding(
                                        start = if (msg.mine) 20.dp else 0.dp,
                                        end = if (msg.mine) 0.dp else 12.dp,
                                        top = 5.dp,
                                        bottom = 5.dp,
                                    ),
                            )
                        }
                    }
                }

                if (note.isNotEmpty()) {
                    BasicText(
                        text = note,
                        style = typo.rowMeta.copy(color = colors.danger),
                        modifier = Modifier.padding(horizontal = 14.dp, vertical = 4.dp),
                        maxLines = 1,
                    )
                }

                BhFooter(
                    leftSoftkey = "[Back]",
                    rightSoftkey = "[Reply]",
                    onLeftClick = onBack,
                    onRightClick = onOpenCompose,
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

                BasicText(
                    text = "TO: ${toInput}_",
                    style = typo.header.copy(color = colors.mainText),
                    modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp),
                    maxLines = 1,
                )
                if (note.isNotEmpty()) {
                    BasicText(
                        text = note,
                        style = typo.rowMeta.copy(color = colors.danger),
                        modifier = Modifier.padding(horizontal = 14.dp, vertical = 2.dp),
                        maxLines = 1,
                    )
                }
                BhDivider()
                Spacer(modifier = Modifier.height(4.dp))

                LazyColumn(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth(),
                ) {
                    if (filteredContacts.isEmpty()) {
                        item(key = "no_contacts") {
                            BasicText(
                                text = if (toInput.isNotEmpty()) "ENTER TO MESSAGE $toInput" else "TYPE NUMBER OR NAME",
                                style = typo.rowMeta.copy(color = colors.hint),
                                modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp),
                            )
                        }
                    } else {
                        itemsIndexed(
                            filteredContacts,
                            key = { idx, c -> "${c.name}_${c.number}_$idx" },
                        ) { idx, c ->
                            BhListRow(
                                label = c.name,
                                meta = c.number,
                                selected = idx == selectedContactIndex,
                                onClick = { onPickRecipient(c.number) },
                            )
                        }
                    }
                }

                BhFooter(
                    leftSoftkey = "[Back]",
                    rightSoftkey = "[Open]",
                    onLeftClick = onBack,
                    onRightClick = {
                        val chosen = filteredContacts.getOrNull(selectedContactIndex)?.number
                            ?: toInput.trim()
                        if (chosen.isNotEmpty()) onPickRecipient(chosen)
                    },
                )
            }

            MessagesViewMode.Compose -> {
                Column(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp, vertical = 10.dp),
                ) {
                    BasicText(
                        text = "${draftText}_",
                        style = typo.body.copy(color = colors.mainText),
                        modifier = Modifier.fillMaxWidth(),
                    )
                }

                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp, vertical = 4.dp),
                ) {
                    BasicText(
                        text = note.ifEmpty { "ALT+ENTER SEND" },
                        style = typo.rowMeta.copy(color = if (note.isNotEmpty()) colors.danger else colors.hint),
                        maxLines = 1,
                    )
                }

                BhFooter(
                    leftSoftkey = "[Back]",
                    rightSoftkey = "[Send]",
                    onLeftClick = onBack,
                    onRightClick = onSendDraft,
                )
            }
        }
    }
}
