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

data class ContactDirectoryRow(
    val name: String,
    val number: String,
)

@Composable
fun ContactsScreen(
    status: BhStatusBarState,
    filterQuery: String,
    contacts: List<ContactDirectoryRow>,
    totalCount: Int,
    selectedIndex: Int,
    onSelectIndex: (Int) -> Unit,
    onCall: (String) -> Unit,
    onMessage: (String) -> Unit,
    onClearFilter: () -> Unit,
    onOpenPhone: () -> Unit,
    onBack: () -> Unit,
) {
    val colors = BhTheme.colors
    val typo = BhTheme.typography
    val selected = contacts.getOrNull(selectedIndex)

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(colors.background),
    ) {
        BhStatusStrip(state = status)
        BhHeader(
            title = "CONTACTS DIRECTORY",
            subtitle = "$totalCount SAVED",
            leftLabel = "◄ HOME",
            rightLabel = "DIAL ▸",
            onLeftClick = onBack,
            onRightClick = onOpenPhone,
        )

        BhFilterBar(
            prefix = "find:",
            query = filterQuery,
            placeholder = "type name or digits to filter...",
            countLabel = "${contacts.size}/$totalCount",
            onClear = onClearFilter,
        )

        LazyColumn(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
                .padding(horizontal = 10.dp, vertical = 4.dp),
            verticalArrangement = Arrangement.spacedBy(5.dp),
        ) {
            if (contacts.isEmpty()) {
                item(key = "empty") {
                    BasicText(
                        text = if (filterQuery.isNotEmpty()) {
                            "NO CONTACTS MATCHING \"$filterQuery\""
                        } else {
                            "NO CONTACTS FOUND ON DEVICE"
                        },
                        style = typo.rowSub.copy(color = colors.hint),
                        modifier = Modifier.padding(8.dp),
                    )
                }
            } else {
                itemsIndexed(
                    contacts,
                    key = { idx, c -> "${c.name}_${c.number}_$idx" },
                ) { idx, c ->
                    val isSelected = idx == selectedIndex
                    BhListRow(
                        title = c.name,
                        subtitle = c.number,
                        prefix = if (isSelected) ">" else " ",
                        prefixAccent = isSelected,
                        rightText = if (isSelected) "↵ CALL" else "",
                        rightHighlight = isSelected,
                        selected = isSelected,
                        onClick = {
                            if (isSelected) onCall(c.number) else onSelectIndex(idx)
                        },
                    )
                }
            }
        }

        BhKeyHintBar("TYPE FILTER · ↑↓ SELECT · ↵ CALL · ESC CLR/HOME")

        BhActionButtons(
            buttons = listOf(
                BhButtonSpec(
                    label = "↵ CALL",
                    selected = selected != null,
                    onClick = { selected?.let { onCall(it.number) } },
                ),
                BhButtonSpec(
                    label = "SMS",
                    onClick = { selected?.let { onMessage(it.number) } },
                ),
                BhButtonSpec(
                    label = "HOME",
                    onClick = onBack,
                ),
            ),
        )
    }
}
