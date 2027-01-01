package com.blackhand.os

import android.content.Intent
import android.content.pm.ApplicationInfo
import android.os.Bundle
import android.view.KeyEvent
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import com.blackhand.os.lockdown.BootGuard
import com.blackhand.os.lockdown.LockdownManager
import com.blackhand.os.phone.CallRepository
import com.blackhand.os.phone.ContactEntry
import com.blackhand.os.phone.ContactsLookup
import com.blackhand.os.phone.PhoneApps
import com.blackhand.os.phone.PhoneStatus
import com.blackhand.os.phone.RecentCall
import com.blackhand.os.phone.SmsMessageItem
import com.blackhand.os.phone.SmsRepository
import com.blackhand.os.phone.SmsThreadSummary
import com.blackhand.os.phone.StatusSnapshot
import com.blackhand.os.ui.BhAction
import com.blackhand.os.ui.BhInputMode
import com.blackhand.os.ui.BhKey
import com.blackhand.os.ui.BlackHandTheme
import com.blackhand.os.ui.ContactPickerRow
import com.blackhand.os.ui.HomeRowItem
import com.blackhand.os.ui.HomeScreen
import com.blackhand.os.ui.KeyMap
import com.blackhand.os.ui.MessageThreadRow
import com.blackhand.os.ui.MessagesScreen
import com.blackhand.os.ui.MessagesViewMode
import com.blackhand.os.ui.PhoneCallRow
import com.blackhand.os.ui.PhoneScreen
import com.blackhand.os.ui.RecoveryScreen
import com.blackhand.os.ui.SettingsRowItem
import com.blackhand.os.ui.SettingsScreen
import com.blackhand.os.ui.ThreadMessageRow
import kotlinx.coroutines.delay

class MainActivity : ComponentActivity() {

    private enum class Screen { Home, Phone, Messages, Settings }

    private lateinit var bootGuard: BootGuard
    private lateinit var lockdown: LockdownManager
    private lateinit var apps: PhoneApps
    private lateinit var phoneStatus: PhoneStatus
    private lateinit var contacts: ContactsLookup
    private lateinit var callRepo: CallRepository
    private lateinit var smsRepo: SmsRepository

    private var showingRecovery by mutableStateOf(false)
    private var crashTripped by mutableStateOf(false)
    private var screen by mutableStateOf(Screen.Home)
    private var selectedIndex by mutableIntStateOf(0)
    private var darkMode by mutableStateOf(true)
    private var status by mutableStateOf(StatusSnapshot(0, false, "", "00:00", 100, false))

    // Home badges
    private var missedCallsCount by mutableIntStateOf(0)
    private var unreadSmsCount by mutableIntStateOf(0)

    // Phone screen state
    private var dialNumber by mutableStateOf("")
    private var phoneNote by mutableStateOf("")
    private var recentCalls by mutableStateOf<List<RecentCall>>(emptyList())
    private var phoneSelectedIndex by mutableIntStateOf(0)

    // Messages screen state
    private var messagesMode by mutableStateOf(MessagesViewMode.List)
    private var messagesFilter by mutableStateOf("")
    private var smsThreads by mutableStateOf<List<SmsThreadSummary>>(emptyList())
    private var messagesSelectedIndex by mutableIntStateOf(0)
    private var activeSmsAddress by mutableStateOf("")
    private var activeSmsThreadId by mutableStateOf<Long?>(null)
    private var activeSmsTitle by mutableStateOf("")
    private var activeThreadMessages by mutableStateOf<List<SmsMessageItem>>(emptyList())
    private var threadScrollOffset by mutableIntStateOf(0)
    private var toInput by mutableStateOf("")
    private var contactList by mutableStateOf<List<ContactEntry>>(emptyList())
    private var toSelectedIndex by mutableIntStateOf(0)
    private var draftText by mutableStateOf("")
    private var messagesNote by mutableStateOf("")

    private val isDebuggable: Boolean
        get() = (applicationInfo.flags and ApplicationInfo.FLAG_DEBUGGABLE) != 0

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        bootGuard = BootGuard(this)
        lockdown = LockdownManager(this)
        apps = PhoneApps(this)
        phoneStatus = PhoneStatus(this)
        contacts = ContactsLookup(this)
        callRepo = CallRepository(this, contacts)
        smsRepo = SmsRepository(this, contacts)

        val uiPrefs = getSharedPreferences("bh_ui_prefs", MODE_PRIVATE)
        darkMode = uiPrefs.getBoolean(KEY_DARK_MODE, true)
        status = phoneStatus.read()

        val tripped = savedInstanceState == null && bootGuard.recordStartAndCheckTrip()
        if (tripped) {
            lockdown.armed = false
        }
        crashTripped = tripped
        showingRecovery = !lockdown.armed

        enableEdgeToEdge()
        window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN)
        hideSystemBars()

        setContent {
            LaunchedEffect(Unit) {
                while (true) {
                    refreshLiveState()
                    delay(5_000L)
                }
            }

            BlackHandTheme(darkMode = darkMode) {
                if (showingRecovery) {
                    RecoveryScreen(
                        signalBars = status.signalBars,
                        connected = status.connected,
                        time = status.timeText,
                        batteryPercent = status.batteryPercent,
                        isCharging = status.isCharging,
                        crashTripped = crashTripped,
                        selectedButton = selectedIndex.coerceIn(0, 1),
                        onRearm = { rearmAndRestart() },
                        onExitToAndroid = { exitAndClear() },
                    )
                } else {
                    when (screen) {
                        Screen.Home -> {
                            val rows = buildHomeRows()
                            HomeScreen(
                                signalBars = status.signalBars,
                                connected = status.connected,
                                time = status.timeText,
                                batteryPercent = status.batteryPercent,
                                isCharging = status.isCharging,
                                rows = rows,
                                selectedIndex = selectedIndex.coerceIn(0, (rows.size - 1).coerceAtLeast(0)),
                                onSelectRow = { selectedIndex = it },
                            )
                        }

                        Screen.Phone -> {
                            val callRows = recentCalls.map {
                                PhoneCallRow(
                                    id = it.id,
                                    number = it.number,
                                    label = it.displayName,
                                    detail = it.detail,
                                    missed = it.missed,
                                )
                            }
                            PhoneScreen(
                                signalBars = status.signalBars,
                                connected = status.connected,
                                signalLabel = status.signalLabel,
                                time = status.timeText,
                                batteryPercent = status.batteryPercent,
                                isCharging = status.isCharging,
                                dialNumber = dialNumber,
                                note = phoneNote,
                                recentCalls = callRows,
                                selectedIndex = phoneSelectedIndex.coerceIn(0, (callRows.size - 1).coerceAtLeast(0)),
                                onSelectRecent = { phoneSelectedIndex = it },
                                onCall = { num -> placeCallFromUi(num) },
                                onMessageNumber = { num -> openSmsThreadForAddress(num) },
                                onTypeChar = { ch ->
                                    if (dialNumber.length < MAX_NUMBER_LEN) {
                                        dialNumber += ch
                                        phoneNote = ""
                                    }
                                },
                                onBackspace = {
                                    if (dialNumber.isNotEmpty()) {
                                        dialNumber = dialNumber.dropLast(1)
                                    }
                                },
                                onBack = { navigateHome() },
                            )
                        }

                        Screen.Messages -> {
                            val threadRows = smsThreads.map {
                                MessageThreadRow(
                                    threadId = it.threadId,
                                    address = it.address,
                                    label = it.displayName,
                                    preview = it.preview,
                                    rightText = if (it.unreadCount > 0) "${it.unreadCount} NEW" else it.timeLabel,
                                    hasUnread = it.unreadCount > 0,
                                )
                            }
                            val msgRows = activeThreadMessages.map {
                                ThreadMessageRow(id = it.id, body = it.body, mine = it.mine)
                            }
                            val pickerRows = contactList.map {
                                ContactPickerRow(name = it.name, number = it.number)
                            }
                            MessagesScreen(
                                signalBars = status.signalBars,
                                connected = status.connected,
                                time = status.timeText,
                                batteryPercent = status.batteryPercent,
                                isCharging = status.isCharging,
                                mode = messagesMode,
                                filterQuery = messagesFilter,
                                threads = threadRows,
                                selectedListIndex = messagesSelectedIndex,
                                activeAddress = activeSmsAddress,
                                activeTitle = activeSmsTitle,
                                threadMessages = msgRows,
                                threadScrollOffset = threadScrollOffset,
                                toInput = toInput,
                                contacts = pickerRows,
                                selectedContactIndex = toSelectedIndex,
                                draftText = draftText,
                                note = messagesNote,
                                onOpenNewMessage = { openNewMessageTo() },
                                onOpenThread = { row -> openSmsThread(row.address, row.threadId, row.label) },
                                onPickRecipient = { addr -> openSmsThreadForAddress(addr) },
                                onOpenCompose = { openSmsCompose() },
                                onSendDraft = { sendCurrentDraft() },
                                onBack = { handleMessagesBack() },
                            )
                        }

                        Screen.Settings -> {
                            val rows = buildSettingsRows()
                            SettingsScreen(
                                signalBars = status.signalBars,
                                connected = status.connected,
                                time = status.timeText,
                                batteryPercent = status.batteryPercent,
                                isCharging = status.isCharging,
                                rows = rows,
                                selectedIndex = selectedIndex.coerceIn(0, (rows.size - 1).coerceAtLeast(0)),
                                onSelectRow = { selectedIndex = it },
                                onBack = { navigateHome() },
                            )
                        }
                    }
                }
            }
        }
    }

    override fun onResume() {
        super.onResume()
        hideSystemBars()
        lockdown.engage(this) // grants own permissions + enters Lock Task if Device Owner
        refreshLiveState()
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        if (intent.action == Intent.ACTION_MAIN && intent.hasCategory(Intent.CATEGORY_HOME)) {
            saveDraftIfAny()
            if (!showingRecovery) {
                navigateHome()
            }
        }
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val bhKey = KeyMap.fromAndroidKeyEvent(event) ?: return super.dispatchKeyEvent(event)
        if (event.repeatCount > 0 &&
            bhKey !is BhKey.Up &&
            bhKey !is BhKey.Down &&
            bhKey !is BhKey.Backspace
        ) {
            return true
        }

        val inputMode = currentInputMode()
        val action = KeyMap.map(inputMode, bhKey) ?: return super.dispatchKeyEvent(event)
        return handleAction(action)
    }

    private fun currentInputMode(): BhInputMode {
        if (showingRecovery) return BhInputMode.Menu
        return when (screen) {
            Screen.Home, Screen.Settings -> BhInputMode.Menu
            Screen.Phone -> BhInputMode.Dialer
            Screen.Messages -> when (messagesMode) {
                MessagesViewMode.List -> BhInputMode.FilterList
                MessagesViewMode.To -> BhInputMode.FilterList
                MessagesViewMode.Thread -> BhInputMode.Menu
                MessagesViewMode.Compose -> BhInputMode.TextBox
            }
        }
    }

    private fun handleAction(action: BhAction): Boolean {
        if (showingRecovery) {
            when (action) {
                BhAction.MoveUp, BhAction.MoveDown -> selectedIndex = if (selectedIndex == 0) 1 else 0
                BhAction.Activate -> if (selectedIndex == 0) rearmAndRestart() else exitAndClear()
                BhAction.Back -> return true
                else -> return false
            }
            return true
        }

        return when (screen) {
            Screen.Home -> handleMenuAction(buildHomeRows().size, action) { idx ->
                buildHomeRows()[idx].onOpen()
            }
            Screen.Settings -> handleMenuAction(buildSettingsRows().size, action) { idx ->
                buildSettingsRows()[idx].onActivate()
            }
            Screen.Phone -> handlePhoneAction(action)
            Screen.Messages -> handleMessagesAction(action)
        }
    }

    private fun handleMenuAction(count: Int, action: BhAction, onActivate: (Int) -> Unit): Boolean {
        if (count == 0) return false
        when (action) {
            BhAction.MoveUp -> selectedIndex = (selectedIndex - 1 + count) % count
            BhAction.MoveDown -> selectedIndex = (selectedIndex + 1) % count
            BhAction.Activate -> onActivate(selectedIndex.coerceIn(0, count - 1))
            BhAction.Back -> {
                if (screen != Screen.Home) {
                    saveDraftIfAny()
                    navigateHome()
                }
            }
            else -> return false
        }
        return true
    }

    private fun handlePhoneAction(action: BhAction): Boolean {
        when (action) {
            is BhAction.TypeChar -> {
                if (dialNumber.length < MAX_NUMBER_LEN) {
                    dialNumber += action.char
                    phoneNote = ""
                }
            }
            BhAction.DeleteChar -> {
                if (dialNumber.isNotEmpty()) {
                    dialNumber = dialNumber.dropLast(1)
                }
            }
            BhAction.MoveUp -> {
                if (dialNumber.isEmpty() && recentCalls.isNotEmpty()) {
                    phoneSelectedIndex = (phoneSelectedIndex - 1 + recentCalls.size) % recentCalls.size
                }
            }
            BhAction.MoveDown -> {
                if (dialNumber.isEmpty() && recentCalls.isNotEmpty()) {
                    phoneSelectedIndex = (phoneSelectedIndex + 1) % recentCalls.size
                }
            }
            BhAction.Activate -> {
                val target = dialNumber.ifEmpty { recentCalls.getOrNull(phoneSelectedIndex)?.number.orEmpty() }
                if (target.isNotEmpty()) {
                    placeCallFromUi(target)
                } else {
                    phoneNote = "TYPE A NUMBER"
                }
            }
            BhAction.Back -> {
                if (dialNumber.isNotEmpty()) {
                    dialNumber = ""
                    phoneNote = ""
                } else {
                    navigateHome()
                }
            }
            else -> return false
        }
        return true
    }

    private fun handleMessagesAction(action: BhAction): Boolean {
        when (messagesMode) {
            MessagesViewMode.List -> {
                val filtered = filteredSmsThreads()
                val totalRows = filtered.size + 1 // +1 for NEW MESSAGE
                when (action) {
                    is BhAction.TypeChar -> {
                        messagesFilter += action.char
                        messagesSelectedIndex = if (filteredSmsThreads().isNotEmpty()) 1 else 0
                    }
                    BhAction.DeleteChar -> {
                        if (messagesFilter.isNotEmpty()) {
                            messagesFilter = messagesFilter.dropLast(1)
                            messagesSelectedIndex = 0
                        }
                    }
                    BhAction.MoveUp -> {
                        messagesSelectedIndex = (messagesSelectedIndex - 1 + totalRows) % totalRows
                    }
                    BhAction.MoveDown -> {
                        messagesSelectedIndex = (messagesSelectedIndex + 1) % totalRows
                    }
                    BhAction.Activate -> {
                        if (messagesSelectedIndex == 0) {
                            openNewMessageTo()
                        } else {
                            val chosen = filtered.getOrNull(messagesSelectedIndex - 1)
                            if (chosen != null) {
                                openSmsThread(chosen.address, chosen.threadId, chosen.displayName)
                            }
                        }
                    }
                    BhAction.Back -> handleMessagesBack()
                    else -> return false
                }
            }

            MessagesViewMode.To -> {
                val filtered = filteredContacts()
                when (action) {
                    is BhAction.TypeChar -> {
                        toInput += action.char
                        toSelectedIndex = 0
                        messagesNote = ""
                    }
                    BhAction.DeleteChar -> {
                        if (toInput.isNotEmpty()) {
                            toInput = toInput.dropLast(1)
                            toSelectedIndex = 0
                        }
                    }
                    BhAction.MoveUp -> {
                        if (filtered.isNotEmpty()) {
                            toSelectedIndex = (toSelectedIndex - 1 + filtered.size) % filtered.size
                        }
                    }
                    BhAction.MoveDown -> {
                        if (filtered.isNotEmpty()) {
                            toSelectedIndex = (toSelectedIndex + 1) % filtered.size
                        }
                    }
                    BhAction.Activate -> {
                        val chosen = filtered.getOrNull(toSelectedIndex)?.number ?: toInput.trim()
                        if (chosen.isNotEmpty()) {
                            openSmsThreadForAddress(chosen)
                        } else {
                            messagesNote = "TYPE NUMBER OR PICK"
                        }
                    }
                    BhAction.Back -> handleMessagesBack()
                    else -> return false
                }
            }

            MessagesViewMode.Thread -> {
                when (action) {
                    BhAction.MoveUp -> {
                        if (activeThreadMessages.isNotEmpty()) {
                            threadScrollOffset = (threadScrollOffset + 1)
                                .coerceAtMost((activeThreadMessages.size - 1).coerceAtLeast(0))
                        }
                    }
                    BhAction.MoveDown -> {
                        if (threadScrollOffset > 0) threadScrollOffset--
                    }
                    BhAction.Activate -> openSmsCompose()
                    BhAction.Back -> handleMessagesBack()
                    else -> return false
                }
            }

            MessagesViewMode.Compose -> {
                when (action) {
                    is BhAction.TypeChar -> {
                        draftText += action.char
                        messagesNote = ""
                    }
                    BhAction.NewLine -> {
                        draftText += '\n'
                    }
                    BhAction.DeleteChar -> {
                        if (draftText.isNotEmpty()) {
                            draftText = draftText.dropLast(1)
                        }
                    }
                    BhAction.Send -> sendCurrentDraft()
                    BhAction.Back -> handleMessagesBack()
                    else -> return false
                }
            }
        }
        return true
    }

    private fun handleMessagesBack() {
        when (messagesMode) {
            MessagesViewMode.Compose -> {
                saveDraftIfAny()
                messagesNote = ""
                messagesMode = MessagesViewMode.Thread
                activeThreadMessages = smsRepo.loadMessages(activeSmsAddress, activeSmsThreadId)
            }
            MessagesViewMode.Thread, MessagesViewMode.To -> {
                messagesNote = ""
                messagesMode = MessagesViewMode.List
                smsThreads = smsRepo.loadThreads()
                messagesSelectedIndex = messagesSelectedIndex.coerceIn(0, smsThreads.size)
            }
            MessagesViewMode.List -> {
                if (messagesFilter.isNotEmpty()) {
                    messagesFilter = ""
                    messagesSelectedIndex = 0
                } else {
                    navigateHome()
                }
            }
        }
    }

    private fun openPhoneScreen() {
        dialNumber = ""
        phoneNote = ""
        recentCalls = callRepo.loadRecent()
        callRepo.markMissedSeen(recentCalls)
        missedCallsCount = 0
        phoneSelectedIndex = 0
        screen = Screen.Phone
    }

    private fun placeCallFromUi(number: String) {
        val error = callRepo.placeCall(number)
        if (error != null) {
            phoneNote = error
        } else {
            dialNumber = ""
            phoneNote = ""
        }
    }

    private fun openMessagesScreen() {
        messagesFilter = ""
        messagesNote = ""
        messagesMode = MessagesViewMode.List
        smsThreads = smsRepo.loadThreads()
        messagesSelectedIndex = 0
        screen = Screen.Messages
    }

    private fun openNewMessageTo() {
        toInput = ""
        messagesNote = ""
        contactList = contacts.listAll()
        toSelectedIndex = 0
        messagesMode = MessagesViewMode.To
    }

    private fun openSmsThreadForAddress(address: String) {
        val existing = smsThreads.firstOrNull { it.address == address }
        val title = existing?.displayName ?: contacts.displayNameFor(address) ?: address
        openSmsThread(address, existing?.threadId, title)
    }

    private fun openSmsThread(address: String, threadId: Long?, title: String) {
        activeSmsAddress = address
        activeSmsThreadId = threadId
        activeSmsTitle = title
        threadScrollOffset = 0
        messagesNote = ""
        activeThreadMessages = smsRepo.loadMessages(address, threadId)
        screen = Screen.Messages
        messagesMode = MessagesViewMode.Thread
    }

    private fun openSmsCompose() {
        draftText = smsRepo.loadDraft(activeSmsAddress)
        messagesNote = ""
        messagesMode = MessagesViewMode.Compose
    }

    private fun sendCurrentDraft() {
        val err = smsRepo.sendText(activeSmsAddress, draftText)
        if (err != null) {
            messagesNote = err
            return
        }
        draftText = ""
        messagesNote = "SENT"
        messagesMode = MessagesViewMode.Thread
        threadScrollOffset = 0
        activeThreadMessages = smsRepo.loadMessages(activeSmsAddress, activeSmsThreadId)
        smsThreads = smsRepo.loadThreads()
    }

    private fun filteredSmsThreads(): List<SmsThreadSummary> =
        if (messagesFilter.isBlank()) {
            smsThreads
        } else {
            smsThreads.filter {
                it.displayName.contains(messagesFilter, ignoreCase = true) ||
                    it.address.contains(messagesFilter, ignoreCase = true) ||
                    it.preview.contains(messagesFilter, ignoreCase = true)
            }
        }

    private fun filteredContacts(): List<ContactEntry> =
        if (toInput.isBlank()) {
            contactList
        } else {
            contactList.filter {
                it.name.contains(toInput, ignoreCase = true) ||
                    it.number.contains(toInput, ignoreCase = true)
            }
        }

    private fun refreshLiveState() {
        status = phoneStatus.read()
        missedCallsCount = callRepo.missedBadgeCount()
        unreadSmsCount = smsRepo.unreadTotal()
        when (screen) {
            Screen.Phone -> recentCalls = callRepo.loadRecent()
            Screen.Messages -> {
                if (messagesMode == MessagesViewMode.List) {
                    smsThreads = smsRepo.loadThreads()
                } else if (messagesMode == MessagesViewMode.Thread && activeSmsAddress.isNotEmpty()) {
                    activeThreadMessages = smsRepo.loadMessages(activeSmsAddress, activeSmsThreadId)
                }
            }
            else -> Unit
        }
    }

    private fun buildHomeRows(): List<HomeRowItem> = buildList {
        add(
            HomeRowItem(
                id = "phone",
                label = "PHONE",
                badge = if (missedCallsCount > 0) "$missedCallsCount MISSED" else "",
                danger = missedCallsCount > 0,
                onOpen = { openPhoneScreen() },
            )
        )
        add(
            HomeRowItem(
                id = "messages",
                label = "MESSAGES",
                badge = if (unreadSmsCount > 0) "$unreadSmsCount NEW" else "",
                badgeHighlight = unreadSmsCount > 0,
                onOpen = { openMessagesScreen() },
            )
        )
        apps.camera?.let { pkg ->
            add(HomeRowItem(id = "camera", label = "CAMERA", onOpen = { apps.open(pkg) }))
        }
        add(
            HomeRowItem(
                id = "settings",
                label = "SETTINGS",
                onOpen = {
                    screen = Screen.Settings
                    selectedIndex = 0
                },
            )
        )
        if (lockdown.isDeviceOwner()) {
            add(
                HomeRowItem(
                    id = "hand_white",
                    label = "HAND WHITE",
                    onOpen = { lockdown.lockNow() },
                )
            )
        }
    }

    private fun buildSettingsRows(): List<SettingsRowItem> = buildList {
        add(
            SettingsRowItem(
                id = "theme",
                label = "COLOUR MODE",
                meta = if (darkMode) "DARK" else "DAY",
                onActivate = { toggleDarkMode() },
            )
        )
        if (isDebuggable && lockdown.isDeviceOwner()) {
            add(
                SettingsRowItem(
                    id = "exit_lockdown",
                    label = "EXIT TO ANDROID",
                    meta = "DEBUG",
                    danger = true,
                    onActivate = { exitAndClear() },
                )
            )
        }
    }

    private fun toggleDarkMode() {
        darkMode = !darkMode
        getSharedPreferences("bh_ui_prefs", MODE_PRIVATE)
            .edit()
            .putBoolean(KEY_DARK_MODE, darkMode)
            .apply()
    }

    private fun navigateHome() {
        screen = Screen.Home
        selectedIndex = 0
        refreshLiveState()
    }

    private fun saveDraftIfAny() {
        if (screen == Screen.Messages && messagesMode == MessagesViewMode.Compose && activeSmsAddress.isNotEmpty()) {
            smsRepo.saveDraft(activeSmsAddress, draftText)
        }
    }

    private fun hideSystemBars() {
        WindowInsetsControllerCompat(window, window.decorView).apply {
            hide(WindowInsetsCompat.Type.systemBars())
            systemBarsBehavior =
                WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
    }

    private fun rearmAndRestart() {
        bootGuard.clearBreaker()
        lockdown.armed = true
        recreate()
    }

    private fun exitAndClear() {
        bootGuard.clearBreaker()
        lockdown.exitLockdown(this)
        finish()
    }

    companion object {
        private const val KEY_DARK_MODE = "dark_mode"
        private const val MAX_NUMBER_LEN = 24
    }
}
