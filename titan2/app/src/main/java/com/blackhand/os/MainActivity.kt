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
import com.blackhand.os.lockdown.PermissionReport
import com.blackhand.os.phone.CallDirection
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
import com.blackhand.os.ui.BhChipSpec
import com.blackhand.os.ui.BhDesignTheme
import com.blackhand.os.ui.BhInputMode
import com.blackhand.os.ui.BhKey
import com.blackhand.os.ui.BhStatusBarState
import com.blackhand.os.ui.BhTextDensity
import com.blackhand.os.ui.BhTtyPhosphor
import com.blackhand.os.ui.BlackHandTheme
import com.blackhand.os.ui.ContactDirectoryRow
import com.blackhand.os.ui.ContactPickerRow
import com.blackhand.os.ui.ContactsScreen
import com.blackhand.os.ui.HomeMenuEntry
import com.blackhand.os.ui.HomeScreen
import com.blackhand.os.ui.HomeTelemetry
import com.blackhand.os.ui.KeyMap
import com.blackhand.os.ui.MessageThreadRow
import com.blackhand.os.ui.MessagesScreen
import com.blackhand.os.ui.MessagesViewMode
import com.blackhand.os.ui.PhoneCallRow
import com.blackhand.os.ui.PhoneScreen
import com.blackhand.os.ui.PhoneTab
import com.blackhand.os.ui.RecoveryScreen
import com.blackhand.os.ui.SettingsRowItem
import com.blackhand.os.ui.SettingsScreen
import com.blackhand.os.ui.ThreadMessageRow
import com.blackhand.os.ui.TtyLine
import com.blackhand.os.ui.TtyLineStyle
import java.time.LocalTime
import kotlinx.coroutines.delay

class MainActivity : ComponentActivity() {

    private enum class Screen { Home, Phone, Messages, Contacts, Settings }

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
    private var homeMenuSelectedIndex by mutableIntStateOf(0)

    // Persisted UI theme & display preferences
    private var designTheme by mutableStateOf(BhDesignTheme.Tty)
    private var ttyPhosphor by mutableStateOf(BhTtyPhosphor.Green)
    private var darkMode by mutableStateOf(true)
    private var veilMode by mutableStateOf(false)
    private var textDensity by mutableStateOf(BhTextDensity.Compact)
    private var atelierGuardOpen by mutableStateOf(false)

    private var currentSecond by mutableIntStateOf(LocalTime.now().second)
    private var status by mutableStateOf(
        StatusSnapshot(0, false, "NO SIM", "00:00", "--- -- ---", 100, false, false, false, "NET:0B")
    )
    private var permReport by mutableStateOf(PermissionReport(0, 6, emptyList()))

    // Home TTY shell state
    private var nextLineId = 1L
    private var ttyLines by mutableStateOf<List<TtyLine>>(emptyList())
    private var ttyInput by mutableStateOf("")
    private val commandHistory = ArrayDeque<String>()
    private var historyCursor = -1

    // Live telemetry counts
    private var missedCallsCount by mutableIntStateOf(0)
    private var totalRecentCallsCount by mutableIntStateOf(0)
    private var unreadSmsCount by mutableIntStateOf(0)
    private var totalSmsThreadsCount by mutableIntStateOf(0)
    private var cachedContacts by mutableStateOf<List<ContactEntry>>(emptyList())

    // Phone screen state
    private var phoneTab by mutableStateOf(PhoneTab.Keypad)
    private var dialNumber by mutableStateOf("")
    private var phoneNote by mutableStateOf("")
    private var recentCalls by mutableStateOf<List<RecentCall>>(emptyList())
    private var phoneSelectedIndex by mutableIntStateOf(0)

    // Contacts screen state
    private var contactsFilter by mutableStateOf("")
    private var contactsSelectedIndex by mutableIntStateOf(0)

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
    private var toSelectedIndex by mutableIntStateOf(0)
    private var draftText by mutableStateOf("")
    private var messagesNote by mutableStateOf("")

    // Settings feedback
    private var settingsNote by mutableStateOf("")

    private val isDebuggable: Boolean
        get() = (applicationInfo.flags and ApplicationInfo.FLAG_DEBUGGABLE) != 0

    private val shellHost = object : TtyShellHost {
        override val status get() = this@MainActivity.status
        override val permReport get() = this@MainActivity.permReport
        override val designTheme get() = this@MainActivity.designTheme
        override val ttyPhosphor get() = this@MainActivity.ttyPhosphor
        override val darkMode get() = this@MainActivity.darkMode
        override val veilMode get() = this@MainActivity.veilMode
        override val textDensity get() = this@MainActivity.textDensity
        override val isDeviceOwner get() = lockdown.isDeviceOwner()
        override val isInLockTask get() = lockdown.isInLockTask()
        override val missedCallsCount get() = this@MainActivity.missedCallsCount
        override val totalRecentCallsCount get() = this@MainActivity.totalRecentCallsCount
        override val unreadSmsCount get() = this@MainActivity.unreadSmsCount
        override val totalSmsThreadsCount get() = this@MainActivity.totalSmsThreadsCount
        override val cachedContacts get() = this@MainActivity.cachedContacts

        override fun log(text: String, style: TtyLineStyle) = appendLog(text, style)
        override fun clearLog(banner: String) {
            ttyLines = listOf(TtyLine(nextLineId++, banner, TtyLineStyle.Muted))
        }
        override fun openPhone() = openPhoneScreen()
        override fun placeCall(number: String) = callRepo.placeCall(number)
        override fun openMessages() = openMessagesScreen()
        override fun openSmsCompose(address: String, prefillBody: String?) {
            openSmsThreadForAddress(address)
            if (prefillBody != null) {
                draftText = prefillBody
                messagesNote = "REVIEW & ALT+ENTER TO SEND"
                messagesMode = MessagesViewMode.Compose
            }
        }
        override fun loadThreads(limit: Int) = smsRepo.loadThreads(limit)
        override fun loadRecentCalls(limit: Int) = callRepo.loadRecent(limit)
        override fun openContacts() = openContactsScreen()
        override fun openCamera(): Boolean {
            val pkg = apps.camera ?: return false
            apps.open(pkg)
            return true
        }
        override fun openSettings() = openSettingsScreen()
        override fun lockNow() = lockdown.lockNow()
        override fun setDesignTheme(theme: BhDesignTheme) = selectDesignTheme(theme)
        override fun setTtyPhosphor(phosphor: BhTtyPhosphor) = selectTtyPhosphor(phosphor)
        override fun toggleContrast() = toggleDarkMode()
        override fun toggleVeil() = toggleVeilMode()
        override fun toggleDensity() = toggleTextDensity()
        override fun regrantPermissions(): PermissionReport {
            lockdown.grantOwnPermissions()
            this@MainActivity.permReport = lockdown.permissionReport()
            return this@MainActivity.permReport
        }
        override fun refreshAll() = refreshLiveState()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        bootGuard = BootGuard(this)
        lockdown = LockdownManager(this)
        apps = PhoneApps(this)
        phoneStatus = PhoneStatus(this)
        contacts = ContactsLookup(this)
        callRepo = CallRepository(this, contacts)
        smsRepo = SmsRepository(this, contacts)

        val uiPrefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE)
        designTheme = BhDesignTheme.fromId(uiPrefs.getString(KEY_UI_THEME, BhDesignTheme.Tty.id))
        ttyPhosphor = BhTtyPhosphor.fromId(uiPrefs.getString(KEY_TTY_PHOSPHOR, BhTtyPhosphor.Green.id))
        darkMode = uiPrefs.getBoolean(KEY_DARK_MODE, true)
        veilMode = uiPrefs.getBoolean(KEY_VEIL_MODE, false)
        textDensity = if (uiPrefs.getBoolean(KEY_COMFORT_DENSITY, false)) {
            BhTextDensity.Comfort
        } else {
            BhTextDensity.Compact
        }

        val tripped = savedInstanceState == null && bootGuard.recordStartAndCheckTrip()
        if (tripped) {
            lockdown.armed = false
        }
        crashTripped = tripped
        showingRecovery = !lockdown.armed

        refreshLiveState()
        initTtyBanner()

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

            // Lightweight 1-second clock tick for Monolith hairline horizon & Atelier 28-tick scale
            LaunchedEffect(screen, designTheme) {
                if (screen == Screen.Home && (designTheme == BhDesignTheme.Monolith || designTheme == BhDesignTheme.Atelier)) {
                    while (true) {
                        val now = LocalTime.now()
                        currentSecond = now.second
                        delay(1_000L)
                    }
                }
            }

            BlackHandTheme(
                design = designTheme,
                ttyPhosphor = ttyPhosphor,
                darkMode = darkMode,
                density = textDensity,
            ) {
                val bar = buildStatusBarState()
                if (showingRecovery) {
                    RecoveryScreen(
                        status = bar,
                        crashTripped = crashTripped,
                        selectedButton = selectedIndex.coerceIn(0, 1),
                        onRearm = { rearmAndRestart() },
                        onExitToAndroid = { exitAndClear() },
                    )
                } else {
                    when (screen) {
                        Screen.Home -> {
                            val menuItems = buildHomeMenuEntries()
                            HomeScreen(
                                status = bar,
                                telemetry = buildHomeTelemetry(),
                                menuItems = menuItems,
                                selectedMenuIndex = homeMenuSelectedIndex.coerceIn(0, (menuItems.size - 1).coerceAtLeast(0)),
                                onSelectMenuIndex = { homeMenuSelectedIndex = it },
                                onLockWhite = { lockdown.lockNow() },
                                ttyLines = ttyLines,
                                promptInput = ttyInput,
                                chips = buildHomeChips(),
                            )
                        }

                        Screen.Phone -> {
                            val callRows = recentCalls.map {
                                val prefix = when (it.direction) {
                                    CallDirection.Incoming -> "↙"
                                    CallDirection.Outgoing -> "↗"
                                    CallDirection.Missed -> "✕"
                                    CallDirection.Rejected -> "✕"
                                    CallDirection.Blocked -> "⊘"
                                }
                                PhoneCallRow(
                                    id = it.id,
                                    number = it.number,
                                    label = veilName(it.displayName),
                                    prefix = prefix,
                                    detail = it.detail,
                                    timeLabel = it.timeLabel,
                                    missed = it.missed,
                                )
                            }
                            PhoneScreen(
                                status = bar,
                                tab = phoneTab,
                                dialNumber = dialNumber,
                                matchedContactLabel = findContactMatchForDial(dialNumber),
                                note = phoneNote,
                                recentCalls = callRows,
                                missedTotal = recentCalls.count { it.missed },
                                contactsCount = cachedContacts.size,
                                selectedIndex = phoneSelectedIndex.coerceIn(0, (callRows.size - 1).coerceAtLeast(0)),
                                onSelectTab = { newTab ->
                                    phoneTab = newTab
                                    if (newTab == PhoneTab.Recent) {
                                        recentCalls = callRepo.loadRecent()
                                        callRepo.markMissedSeen(recentCalls)
                                        missedCallsCount = callRepo.missedBadgeCount()
                                    }
                                },
                                onOpenContacts = { openContactsScreen() },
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
                                        phoneNote = ""
                                    }
                                },
                                onClear = {
                                    dialNumber = ""
                                    phoneNote = ""
                                },
                                onBack = { navigateHome() },
                            )
                        }

                        Screen.Contacts -> {
                            val filtered = filteredDirectoryContacts()
                            val rows = filtered.map {
                                ContactDirectoryRow(
                                    name = veilName(it.name),
                                    number = if (veilMode) veilNumber(it.number) else it.number,
                                )
                            }
                            ContactsScreen(
                                status = bar,
                                filterQuery = contactsFilter,
                                contacts = rows,
                                totalCount = cachedContacts.size,
                                selectedIndex = contactsSelectedIndex.coerceIn(0, (rows.size - 1).coerceAtLeast(0)),
                                onSelectIndex = { contactsSelectedIndex = it },
                                onCall = { _ ->
                                    filtered.getOrNull(contactsSelectedIndex)?.let { placeCallFromUi(it.number) }
                                },
                                onMessage = { _ ->
                                    filtered.getOrNull(contactsSelectedIndex)?.let { openSmsThreadForAddress(it.number) }
                                },
                                onClearFilter = {
                                    contactsFilter = ""
                                    contactsSelectedIndex = 0
                                },
                                onOpenPhone = { openPhoneScreen() },
                                onBack = { navigateHome() },
                            )
                        }

                        Screen.Messages -> {
                            val threadRows = smsThreads.map {
                                val hasDraft = it.draftPreview.isNotEmpty()
                                val rawPreview = if (hasDraft) "DRAFT: ${it.draftPreview}" else it.preview
                                val preview = if (veilMode) "▪▪▪▪▪▪ ▪▪▪▪ (VEIL)" else rawPreview
                                val rightTop = when {
                                    it.unreadCount > 0 -> "${it.unreadCount} NEW"
                                    hasDraft -> "DRAFT"
                                    else -> it.timeLabel
                                }
                                val rightSub = if (it.unreadCount > 0 || hasDraft) it.timeLabel else ""
                                MessageThreadRow(
                                    threadId = it.threadId,
                                    address = it.address,
                                    label = veilName(it.displayName),
                                    preview = preview,
                                    rightText = rightTop,
                                    rightSubText = rightSub,
                                    hasUnread = it.unreadCount > 0,
                                    hasDraft = hasDraft,
                                )
                            }
                            val msgRows = activeThreadMessages.map {
                                ThreadMessageRow(it.id, it.body, it.mine, it.timeLabel, it.dayLabel)
                            }
                            val pickerRows = cachedContacts.map {
                                ContactPickerRow(
                                    name = veilName(it.name),
                                    number = if (veilMode) veilNumber(it.number) else it.number,
                                )
                            }
                            val activeDraft = if (activeSmsAddress.isNotEmpty()) {
                                smsRepo.loadDraft(activeSmsAddress).replace('\n', ' ').trim()
                            } else {
                                ""
                            }
                            MessagesScreen(
                                status = bar,
                                mode = messagesMode,
                                filterQuery = messagesFilter,
                                threads = threadRows,
                                unreadTotal = unreadSmsCount,
                                selectedListIndex = messagesSelectedIndex,
                                activeAddress = activeSmsAddress,
                                activeTitle = activeSmsTitle,
                                activeDraftPreview = activeDraft,
                                threadMessages = msgRows,
                                threadScrollOffset = threadScrollOffset,
                                toInput = toInput,
                                contacts = pickerRows,
                                selectedContactIndex = toSelectedIndex,
                                draftText = draftText,
                                note = messagesNote,
                                onClearFilter = {
                                    messagesFilter = ""
                                    messagesSelectedIndex = 0
                                },
                                onClearTo = {
                                    toInput = ""
                                    toSelectedIndex = 0
                                },
                                onClearDraft = {
                                    draftText = ""
                                    messagesNote = ""
                                },
                                onOpenNewMessage = { openNewMessageTo() },
                                onSelectListIndex = { messagesSelectedIndex = it },
                                onOpenThread = { row ->
                                    val real = smsThreads.firstOrNull { it.address == row.address }
                                    openSmsThread(row.address, row.threadId, real?.displayName ?: row.address)
                                },
                                onCallAddress = { addr -> placeCallFromUi(addr) },
                                onPickRecipient = { addr ->
                                    val realContact = cachedContacts.getOrNull(toSelectedIndex)
                                    val target = if (veilMode && realContact != null && veilNumber(realContact.number) == addr) {
                                        realContact.number
                                    } else {
                                        addr
                                    }
                                    openSmsThreadForAddress(target)
                                },
                                onOpenCompose = { openSmsCompose() },
                                onSendDraft = { sendCurrentDraft() },
                                onBack = { handleMessagesBack() },
                            )
                        }

                        Screen.Settings -> {
                            val rows = buildSettingsRows()
                            SettingsScreen(
                                status = bar,
                                activeTheme = designTheme,
                                rows = rows,
                                selectedIndex = selectedIndex.coerceIn(0, (rows.size - 1).coerceAtLeast(0)),
                                feedbackNote = settingsNote,
                                onSelectTheme = { chosen ->
                                    selectDesignTheme(chosen)
                                    settingsNote = "THEME: ${chosen.code} ${chosen.displayName.uppercase()}"
                                },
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
        lockdown.engage(this)
        refreshLiveState()
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        if (intent.action == Intent.ACTION_MAIN && intent.hasCategory(Intent.CATEGORY_HOME)) {
            saveDraftIfAny()
            if (!showingRecovery) navigateHome()
        }
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val bhKey = KeyMap.fromAndroidKeyEvent(event) ?: return super.dispatchKeyEvent(event)
        if (event.repeatCount > 0 && bhKey !is BhKey.Up && bhKey !is BhKey.Down && bhKey !is BhKey.Backspace) {
            return true
        }
        val action = KeyMap.map(currentInputMode(), bhKey) ?: return super.dispatchKeyEvent(event)
        return handleAction(action)
    }

    private fun currentInputMode(): BhInputMode {
        if (showingRecovery) return BhInputMode.Menu
        return when (screen) {
            Screen.Home -> if (designTheme == BhDesignTheme.Tty) BhInputMode.Shell else BhInputMode.LauncherMenu
            Screen.Settings -> BhInputMode.Menu
            Screen.Phone -> BhInputMode.Dialer
            Screen.Contacts -> BhInputMode.FilterList
            Screen.Messages -> when (messagesMode) {
                MessagesViewMode.List, MessagesViewMode.To -> BhInputMode.FilterList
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
            Screen.Home -> if (designTheme == BhDesignTheme.Tty) {
                handleShellAction(action)
            } else {
                handleLauncherMenuAction(action)
            }
            Screen.Settings -> handleSettingsAction(action)
            Screen.Phone -> handlePhoneAction(action)
            Screen.Contacts -> handleContactsAction(action)
            Screen.Messages -> handleMessagesAction(action)
        }
    }

    private fun handleLauncherMenuAction(action: BhAction): Boolean {
        val items = buildHomeMenuEntries()
        if (items.isEmpty()) return false
        when (action) {
            BhAction.MoveUp -> homeMenuSelectedIndex = (homeMenuSelectedIndex - 1 + items.size) % items.size
            BhAction.MoveDown -> homeMenuSelectedIndex = (homeMenuSelectedIndex + 1) % items.size
            BhAction.Activate -> items[homeMenuSelectedIndex.coerceIn(0, items.lastIndex)].onOpen()
            is BhAction.QuickDigit -> {
                if (action.digit == 0) {
                    if (lockdown.isDeviceOwner()) lockdown.lockNow()
                } else {
                    val idx = items.indexOfFirst { it.number == action.digit }
                    if (idx >= 0) {
                        homeMenuSelectedIndex = idx
                        items[idx].onOpen()
                    }
                }
            }
            BhAction.Back -> return true
            else -> return false
        }
        return true
    }

    private fun handleSettingsAction(action: BhAction): Boolean {
        val rows = buildSettingsRows()
        if (rows.isEmpty()) return false
        when (action) {
            BhAction.MoveUp -> selectedIndex = (selectedIndex - 1 + rows.size) % rows.size
            BhAction.MoveDown -> selectedIndex = (selectedIndex + 1) % rows.size
            BhAction.PrevTab -> {
                val all = BhDesignTheme.entries
                val prev = all[(designTheme.ordinal - 1 + all.size) % all.size]
                selectDesignTheme(prev)
                settingsNote = "THEME: ${prev.code} ${prev.displayName.uppercase()}"
            }
            BhAction.NextTab -> {
                val next = designTheme.next()
                selectDesignTheme(next)
                settingsNote = "THEME: ${next.code} ${next.displayName.uppercase()}"
            }
            BhAction.Activate -> rows[selectedIndex.coerceIn(0, rows.lastIndex)].onActivate()
            BhAction.Back -> {
                saveDraftIfAny()
                navigateHome()
            }
            else -> return false
        }
        return true
    }

    private fun handleShellAction(action: BhAction): Boolean {
        when (action) {
            is BhAction.TypeChar -> {
                if (ttyInput.length < MAX_CMD_LEN) {
                    ttyInput += action.char
                    historyCursor = -1
                }
            }
            BhAction.DeleteChar -> if (ttyInput.isNotEmpty()) ttyInput = ttyInput.dropLast(1)
            BhAction.Back -> {
                ttyInput = ""
                historyCursor = -1
            }
            BhAction.Autocomplete -> {
                val matches = TtyShell.autocomplete(ttyInput)
                when (matches.size) {
                    0 -> Unit
                    1 -> ttyInput = matches.first()
                    else -> appendLog("matches: ${matches.joinToString("  ")}", TtyLineStyle.Muted)
                }
            }
            BhAction.MoveUp -> if (commandHistory.isNotEmpty()) {
                historyCursor = (historyCursor + 1).coerceAtMost(commandHistory.size - 1)
                ttyInput = commandHistory[commandHistory.size - 1 - historyCursor]
            }
            BhAction.MoveDown -> if (historyCursor > 0) {
                historyCursor--
                ttyInput = commandHistory[commandHistory.size - 1 - historyCursor]
            } else {
                historyCursor = -1
                ttyInput = ""
            }
            BhAction.Activate -> {
                val cmd = ttyInput.trim()
                ttyInput = ""
                historyCursor = -1
                if (cmd.isNotEmpty()) runTtyCommand(cmd)
            }
            else -> return false
        }
        return true
    }

    private fun runTtyCommand(raw: String) {
        val cmd = raw.trim()
        if (cmd.isEmpty()) return
        if (commandHistory.lastOrNull() != cmd) {
            commandHistory.addLast(cmd)
            if (commandHistory.size > 40) commandHistory.removeFirst()
        }
        TtyShell.execute(cmd, shellHost)
    }

    private fun initTtyBanner() {
        val permState = if (permReport.missing.isEmpty()) {
            "perms ${permReport.granted}/${permReport.total} bound"
        } else {
            "perms ${permReport.granted}/${permReport.total} (${permReport.missing.joinToString()})"
        }
        ttyLines = listOf(
            TtyLine(nextLineId++, "[ok] tty1 online · $permState", TtyLineStyle.Accent),
            TtyLine(nextLineId++, "[nav] 1:phone  2:sms  3:dir  4:cam  5:set  0:white", TtyLineStyle.Dim),
            TtyLine(nextLineId++, "[tip] try \"theme\", \"phos\", \"sysinfo\", or \"help\"", TtyLineStyle.Muted),
        )
    }

    private fun appendLog(text: String, style: TtyLineStyle) {
        val updated = ttyLines + TtyLine(nextLineId++, text, style)
        ttyLines = if (updated.size > 60) updated.takeLast(60) else updated
    }

    private fun buildStatusBarState(): BhStatusBarState {
        val tag = if (showingRecovery) "rec" else when (screen) {
            Screen.Home -> "tty"
            Screen.Phone -> "tel"
            Screen.Messages -> "sms"
            Screen.Contacts -> "dir"
            Screen.Settings -> "set"
        }
        return BhStatusBarState(
            windowTag = tag,
            signalBars = status.signalBars,
            connected = status.connected,
            signalLabel = status.signalLabel,
            netTrafficLabel = status.netTrafficLabel,
            time = status.timeText,
            batteryPercent = status.batteryPercent,
            isCharging = status.isCharging,
            locked = lockdown.isInLockTask(),
            veilMode = veilMode,
        )
    }

    private fun buildHomeMenuEntries(): List<HomeMenuEntry> = buildList {
        var idx = 1
        add(
            HomeMenuEntry(
                id = "phone",
                number = idx++,
                classicLabel = "PHONE",
                monolithLabel = "Phone",
                badgeCount = missedCallsCount,
                onOpen = { openPhoneScreen() },
            ),
        )
        add(
            HomeMenuEntry(
                id = "sms",
                number = idx++,
                classicLabel = "SMS",
                monolithLabel = "Messages",
                badgeCount = unreadSmsCount,
                onOpen = { openMessagesScreen() },
            ),
        )
        add(
            HomeMenuEntry(
                id = "contacts",
                number = idx++,
                classicLabel = "CONTACTS",
                monolithLabel = "Contacts",
                badgeCount = 0,
                onOpen = { openContactsScreen() },
            ),
        )
        if (apps.camera != null) {
            add(
                HomeMenuEntry(
                    id = "camera",
                    number = idx++,
                    classicLabel = "CAMERA",
                    monolithLabel = "Camera",
                    badgeCount = 0,
                    onOpen = { apps.camera?.let { apps.open(it) } },
                ),
            )
        }
        add(
            HomeMenuEntry(
                id = "settings",
                number = idx,
                classicLabel = "SETTINGS",
                monolithLabel = "Settings",
                badgeCount = 0,
                onOpen = { openSettingsScreen() },
            ),
        )
    }

    private fun buildHomeTelemetry(): HomeTelemetry {
        val alert = when {
            status.batteryPercent in 0..15 && !status.isCharging ->
                "! LOW BATTERY (${status.batteryPercent}%) — CONNECT POWER"
            permReport.missing.isNotEmpty() ->
                "! PERMS MISSING (${permReport.missing.joinToString()}) — RUN \"perms\""
            unreadSmsCount > 0 && missedCallsCount > 0 ->
                "● $unreadSmsCount UNREAD SMS · $missedCallsCount MISSED CALLS"
            unreadSmsCount > 0 ->
                "● $unreadSmsCount UNREAD SMS — TYPE \"inbox\" OR \"2\""
            missedCallsCount > 0 ->
                "● $missedCallsCount MISSED CALLS — TYPE \"recents\" OR \"1\""
            else -> ""
        }
        return HomeTelemetry(
            dateText = status.dateText,
            secondOfMinute = currentSecond,
            deviceOwner = lockdown.isDeviceOwner(),
            lockTask = lockdown.isInLockTask(),
            missedCalls = missedCallsCount,
            totalRecentCalls = totalRecentCallsCount,
            unreadSms = unreadSmsCount,
            totalSmsThreads = totalSmsThreadsCount,
            contactsCount = cachedContacts.size,
            permsGranted = permReport.granted,
            permsTotal = permReport.total,
            alertLine = alert,
        )
    }

    private fun buildHomeChips(): List<BhChipSpec> = buildList {
        val phoneLabel = if (missedCallsCount > 0) "1:tel($missedCallsCount)" else "1:tel"
        val smsLabel = if (unreadSmsCount > 0) "2:sms($unreadSmsCount)" else "2:sms"
        add(BhChipSpec(phoneLabel, highlight = missedCallsCount > 0) { runTtyCommand("phone") })
        add(BhChipSpec(smsLabel, highlight = unreadSmsCount > 0) { runTtyCommand("sms") })
        add(BhChipSpec("3:dir") { runTtyCommand("contacts") })
        if (apps.camera != null) add(BhChipSpec("4:cam") { runTtyCommand("cam") })
        add(BhChipSpec("5:set") { runTtyCommand("set") })
        if (lockdown.isDeviceOwner()) add(BhChipSpec("0:white") { runTtyCommand("white") })
    }

    private fun handlePhoneAction(action: BhAction): Boolean {
        when (action) {
            is BhAction.TypeChar -> {
                phoneTab = PhoneTab.Keypad
                if (dialNumber.length < MAX_NUMBER_LEN) {
                    dialNumber += action.char
                    phoneNote = ""
                }
            }
            BhAction.DeleteChar -> if (dialNumber.isNotEmpty()) dialNumber = dialNumber.dropLast(1)
            BhAction.NextTab, BhAction.PrevTab -> {
                phoneTab = if (phoneTab == PhoneTab.Keypad) PhoneTab.Recent else PhoneTab.Keypad
                if (phoneTab == PhoneTab.Recent) {
                    recentCalls = callRepo.loadRecent()
                    callRepo.markMissedSeen(recentCalls)
                    missedCallsCount = callRepo.missedBadgeCount()
                }
            }
            BhAction.MoveUp -> if (phoneTab == PhoneTab.Recent && recentCalls.isNotEmpty()) {
                phoneSelectedIndex = (phoneSelectedIndex - 1 + recentCalls.size) % recentCalls.size
            } else if (dialNumber.isEmpty() && recentCalls.isNotEmpty()) {
                phoneTab = PhoneTab.Recent
            }
            BhAction.MoveDown -> if (phoneTab == PhoneTab.Recent && recentCalls.isNotEmpty()) {
                phoneSelectedIndex = (phoneSelectedIndex + 1) % recentCalls.size
            } else if (dialNumber.isEmpty() && recentCalls.isNotEmpty()) {
                phoneTab = PhoneTab.Recent
            }
            BhAction.Activate -> {
                val target = if (phoneTab == PhoneTab.Keypad) {
                    dialNumber.ifEmpty { recentCalls.getOrNull(phoneSelectedIndex)?.number.orEmpty() }
                } else {
                    recentCalls.getOrNull(phoneSelectedIndex)?.number.orEmpty()
                }
                if (target.isNotEmpty()) placeCallFromUi(target) else phoneNote = "ENTER A NUMBER FIRST"
            }
            BhAction.Back -> when {
                phoneTab == PhoneTab.Keypad && dialNumber.isNotEmpty() -> {
                    dialNumber = ""
                    phoneNote = ""
                }
                phoneTab == PhoneTab.Recent -> phoneTab = PhoneTab.Keypad
                else -> navigateHome()
            }
            else -> return false
        }
        return true
    }

    private fun handleContactsAction(action: BhAction): Boolean {
        val filtered = filteredDirectoryContacts()
        when (action) {
            is BhAction.TypeChar -> {
                contactsFilter += action.char
                contactsSelectedIndex = 0
            }
            BhAction.DeleteChar -> if (contactsFilter.isNotEmpty()) {
                contactsFilter = contactsFilter.dropLast(1)
                contactsSelectedIndex = 0
            }
            BhAction.MoveUp -> if (filtered.isNotEmpty()) {
                contactsSelectedIndex = (contactsSelectedIndex - 1 + filtered.size) % filtered.size
            }
            BhAction.MoveDown -> if (filtered.isNotEmpty()) {
                contactsSelectedIndex = (contactsSelectedIndex + 1) % filtered.size
            }
            BhAction.Activate -> filtered.getOrNull(contactsSelectedIndex)?.let { placeCallFromUi(it.number) }
            BhAction.NextTab -> openPhoneScreen()
            BhAction.Back -> if (contactsFilter.isNotEmpty()) {
                contactsFilter = ""
                contactsSelectedIndex = 0
            } else {
                navigateHome()
            }
            else -> return false
        }
        return true
    }

    private fun handleMessagesAction(action: BhAction): Boolean = when (messagesMode) {
        MessagesViewMode.List -> {
            val filtered = filteredSmsThreads()
            when (action) {
                is BhAction.TypeChar -> {
                    messagesFilter += action.char
                    messagesSelectedIndex = 0
                }
                BhAction.DeleteChar -> if (messagesFilter.isNotEmpty()) {
                    messagesFilter = messagesFilter.dropLast(1)
                    messagesSelectedIndex = 0
                }
                BhAction.MoveUp -> if (filtered.isNotEmpty()) {
                    messagesSelectedIndex = (messagesSelectedIndex - 1 + filtered.size) % filtered.size
                }
                BhAction.MoveDown -> if (filtered.isNotEmpty()) {
                    messagesSelectedIndex = (messagesSelectedIndex + 1) % filtered.size
                }
                BhAction.Activate -> {
                    val row = filtered.getOrNull(messagesSelectedIndex)
                    if (row != null) openSmsThread(row.address, row.threadId, row.displayName) else openNewMessageTo()
                }
                BhAction.NextTab -> openNewMessageTo()
                BhAction.Back -> if (messagesFilter.isNotEmpty()) {
                    messagesFilter = ""
                    messagesSelectedIndex = 0
                } else {
                    navigateHome()
                }
                else -> false
            }
            true
        }
        MessagesViewMode.To -> {
            val filtered = filteredToContacts()
            when (action) {
                is BhAction.TypeChar -> {
                    toInput += action.char
                    toSelectedIndex = 0
                    messagesNote = ""
                }
                BhAction.DeleteChar -> if (toInput.isNotEmpty()) {
                    toInput = toInput.dropLast(1)
                    toSelectedIndex = 0
                }
                BhAction.MoveUp -> if (filtered.isNotEmpty()) {
                    toSelectedIndex = (toSelectedIndex - 1 + filtered.size) % filtered.size
                }
                BhAction.MoveDown -> if (filtered.isNotEmpty()) {
                    toSelectedIndex = (toSelectedIndex + 1) % filtered.size
                }
                BhAction.Activate -> {
                    val chosen = filtered.getOrNull(toSelectedIndex)?.number ?: toInput.trim()
                    if (chosen.isNotEmpty()) openSmsThreadForAddress(chosen) else messagesNote = "ENTER A NUMBER OR PICK A CONTACT"
                }
                BhAction.Back -> handleMessagesBack()
                else -> false
            }
            true
        }
        MessagesViewMode.Thread -> {
            when (action) {
                BhAction.MoveUp -> {
                    val maxOffset = (activeThreadMessages.size - 1).coerceAtLeast(0)
                    threadScrollOffset = (threadScrollOffset + 1).coerceAtMost(maxOffset)
                }
                BhAction.MoveDown -> threadScrollOffset = (threadScrollOffset - 1).coerceAtLeast(0)
                BhAction.Activate -> openSmsCompose()
                BhAction.Back -> handleMessagesBack()
                else -> false
            }
            true
        }
        MessagesViewMode.Compose -> {
            when (action) {
                is BhAction.TypeChar -> {
                    draftText += action.char
                    messagesNote = ""
                }
                BhAction.NewLine -> {
                    draftText += "\n"
                    messagesNote = ""
                }
                BhAction.DeleteChar -> if (draftText.isNotEmpty()) draftText = draftText.dropLast(1)
                BhAction.Send -> sendCurrentDraft()
                BhAction.Back -> handleMessagesBack()
                else -> false
            }
            true
        }
    }

    private fun handleMessagesBack() {
        when (messagesMode) {
            MessagesViewMode.Compose -> {
                saveDraftIfAny()
                messagesMode = MessagesViewMode.Thread
                messagesNote = if (draftText.isNotBlank()) "DRAFT SAVED" else ""
            }
            MessagesViewMode.Thread, MessagesViewMode.To -> {
                smsThreads = smsRepo.loadThreads()
                messagesMode = MessagesViewMode.List
                messagesNote = ""
            }
            MessagesViewMode.List -> navigateHome()
        }
    }

    private fun openPhoneScreen() {
        dialNumber = ""
        phoneNote = ""
        phoneTab = PhoneTab.Keypad
        recentCalls = callRepo.loadRecent()
        totalRecentCallsCount = recentCalls.size
        phoneSelectedIndex = 0
        screen = Screen.Phone
    }

    private fun openContactsScreen() {
        contactsFilter = ""
        contactsSelectedIndex = 0
        cachedContacts = contacts.listAll()
        screen = Screen.Contacts
    }

    private fun openSettingsScreen() {
        settingsNote = ""
        atelierGuardOpen = false
        selectedIndex = 0
        screen = Screen.Settings
    }

    private fun placeCallFromUi(number: String) {
        val err = callRepo.placeCall(number)
        if (err != null) phoneNote = err else {
            dialNumber = ""
            phoneNote = ""
        }
    }

    private fun openMessagesScreen() {
        messagesFilter = ""
        messagesNote = ""
        messagesMode = MessagesViewMode.List
        smsThreads = smsRepo.loadThreads()
        totalSmsThreadsCount = smsThreads.size
        messagesSelectedIndex = 0
        screen = Screen.Messages
    }

    private fun openNewMessageTo() {
        toInput = ""
        messagesNote = ""
        cachedContacts = contacts.listAll()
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

    private fun findContactMatchForDial(digits: String): String {
        val clean = digits.filter { it.isDigit() || it == '+' }
        if (clean.length < 3) return ""
        val match = cachedContacts.firstOrNull {
            it.number.filter { c -> c.isDigit() || c == '+' }.contains(clean)
        } ?: return ""
        val name = veilName(match.name)
        val num = if (veilMode) veilNumber(match.number) else match.number
        return "$name · $num"
    }

    private fun veilName(raw: String): String {
        if (!veilMode || raw.isBlank()) return raw
        if (raw.all { it.isDigit() || it == '+' || it == ' ' || it == '-' || it == '(' || it == ')' }) {
            return veilNumber(raw)
        }
        return raw.split(" ").joinToString(" ") { part ->
            if (part.length <= 1) part else part.first() + "▪".repeat((part.length - 1).coerceAtLeast(2))
        }
    }

    private fun veilNumber(raw: String): String {
        if (raw.length <= 4) return "••••"
        return raw.take(3) + "▪▪▪▪" + raw.takeLast(2)
    }

    private fun filteredDirectoryContacts(): List<ContactEntry> =
        if (contactsFilter.isBlank()) cachedContacts else cachedContacts.filter {
            it.name.contains(contactsFilter, ignoreCase = true) || it.number.contains(contactsFilter, ignoreCase = true)
        }

    private fun filteredSmsThreads(): List<SmsThreadSummary> =
        if (messagesFilter.isBlank()) smsThreads else smsThreads.filter {
            it.displayName.contains(messagesFilter, ignoreCase = true) ||
                it.address.contains(messagesFilter, ignoreCase = true) ||
                it.preview.contains(messagesFilter, ignoreCase = true)
        }

    private fun filteredToContacts(): List<ContactEntry> =
        if (toInput.isBlank()) cachedContacts else cachedContacts.filter {
            it.name.contains(toInput, ignoreCase = true) || it.number.contains(toInput, ignoreCase = true)
        }

    private fun refreshLiveState() {
        currentSecond = LocalTime.now().second
        status = phoneStatus.read()
        permReport = lockdown.permissionReport()
        val recent = callRepo.loadRecent(30)
        recentCalls = recent
        totalRecentCallsCount = recent.size
        missedCallsCount = callRepo.missedBadgeCount()
        val threads = smsRepo.loadThreads(40)
        smsThreads = threads
        totalSmsThreadsCount = threads.size
        unreadSmsCount = threads.sumOf { it.unreadCount }
        cachedContacts = contacts.listAll()

        if (screen == Screen.Messages && messagesMode == MessagesViewMode.Thread && activeSmsAddress.isNotEmpty()) {
            activeThreadMessages = smsRepo.loadMessages(activeSmsAddress, activeSmsThreadId)
        }
    }

    private fun buildSettingsRows(): List<SettingsRowItem> = buildList {
        add(
            SettingsRowItem(
                id = "ui_theme",
                section = "DISPLAY",
                title = "Active Theme",
                subtitle = designTheme.tagline,
                valueText = "${designTheme.code} ${designTheme.shortName}",
                onActivate = {
                    val next = designTheme.next()
                    selectDesignTheme(next)
                    settingsNote = "THEME: ${next.code} ${next.displayName.uppercase()}"
                },
            ),
        )
        if (designTheme == BhDesignTheme.Tty) {
            add(
                SettingsRowItem(
                    id = "tty_phosphor",
                    section = "DISPLAY",
                    title = "TTY Phosphor",
                    subtitle = "Cycle P31 Green, VT220 Amber, or Ice White",
                    valueText = ttyPhosphor.label,
                    onActivate = {
                        val next = ttyPhosphor.next()
                        selectTtyPhosphor(next)
                        settingsNote = "PHOSPHOR: ${next.label}"
                    },
                ),
            )
        }
        add(
            SettingsRowItem(
                id = "night_mode",
                section = "DISPLAY",
                title = "Night AMOLED",
                subtitle = if (darkMode) "Pure #000000 OLED low-glare tokens" else "Standard daytime calibrated tokens",
                valueText = if (darkMode) "ON" else "OFF",
                toggleChecked = darkMode,
                onActivate = {
                    toggleDarkMode()
                    settingsNote = "NIGHT AMOLED: ${if (darkMode) "ON" else "OFF"}"
                },
            ),
        )
        add(
            SettingsRowItem(
                id = "veil_mode",
                section = "DISPLAY",
                title = "Veil Privacy Mask",
                subtitle = "Redact contact names & SMS previews in lists",
                valueText = if (veilMode) "ON" else "OFF",
                toggleChecked = veilMode,
                onActivate = {
                    toggleVeilMode()
                    settingsNote = "VEIL PRIVACY: ${if (veilMode) "ON" else "OFF"}"
                },
            ),
        )
        add(
            SettingsRowItem(
                id = "density",
                section = "DISPLAY",
                title = "Text Density",
                subtitle = "Typography scale across all screens",
                valueText = textDensity.name.uppercase(),
                onActivate = {
                    toggleTextDensity()
                    settingsNote = "DENSITY: ${textDensity.name.uppercase()}"
                },
            ),
        )
        add(
            SettingsRowItem(
                id = "lockdown",
                section = "SYSTEM & SECURITY",
                title = "Lockdown Posture",
                subtitle = "Device Owner & Lock Task enforcement",
                valueText = "${if (lockdown.isDeviceOwner()) "DO:ON" else "DO:OFF"} · ${if (lockdown.isInLockTask()) "LK" else "UN"}",
                highlight = lockdown.isDeviceOwner() && lockdown.isInLockTask(),
                onActivate = {
                    refreshLiveState()
                    settingsNote = "POSTURE REFRESHED"
                },
            ),
        )
        add(
            SettingsRowItem(
                id = "perms",
                section = "SYSTEM & SECURITY",
                title = "Runtime Permissions",
                subtitle = if (permReport.missing.isEmpty()) {
                    "Phone, Call Log, SMS, Contacts bound"
                } else {
                    "Missing: ${permReport.missing.joinToString()}"
                },
                valueText = "${permReport.granted}/${permReport.total}",
                danger = permReport.missing.isNotEmpty(),
                onActivate = {
                    lockdown.grantOwnPermissions()
                    refreshLiveState()
                    settingsNote = if (permReport.missing.isEmpty()) {
                        "ALL ${permReport.total} PERMISSIONS VERIFIED"
                    } else {
                        "STILL MISSING: ${permReport.missing.joinToString()}"
                    }
                },
            ),
        )
        add(
            SettingsRowItem(
                id = "radio",
                section = "SYSTEM & SECURITY",
                title = "Radio & Traffic",
                subtitle = "${status.signalLabel} (${status.signalBars}/4 bars) · ${if (status.dataActive) "DATA ON" else "DATA OFF"}",
                valueText = status.netTrafficLabel,
                onActivate = {
                    refreshLiveState()
                    settingsNote = "RADIO TELEMETRY REFRESHED"
                },
            ),
        )
        add(
            SettingsRowItem(
                id = "power",
                section = "SYSTEM & SECURITY",
                title = "Clock & Power",
                subtitle = "${status.dateText} ${status.timeText} · ${if (status.isCharging) "CHARGING" else "ON BATTERY"}",
                valueText = "${status.batteryPercent}%",
                danger = status.batteryPercent in 0..15 && !status.isCharging,
                onActivate = { refreshLiveState() },
            ),
        )

        val hasDeviceActions = lockdown.isDeviceOwner()
        if (hasDeviceActions) {
            if (designTheme == BhDesignTheme.Atelier && !atelierGuardOpen) {
                add(
                    SettingsRowItem(
                        id = "atelier_guard",
                        section = "ACTIONS",
                        title = "▲ LIFT SAFETY GUARD",
                        subtitle = "Reveal Hand White Lock & Exit Android",
                        valueText = "GUARD",
                        danger = true,
                        onActivate = {
                            atelierGuardOpen = true
                            settingsNote = "SAFETY GUARD LIFTED"
                        },
                    ),
                )
            } else {
                if (designTheme == BhDesignTheme.Atelier) {
                    add(
                        SettingsRowItem(
                            id = "atelier_guard_close",
                            section = "ACTIONS",
                            title = "CLOSE SAFETY GUARD",
                            subtitle = "Re-cover Hand White & Exit controls",
                            valueText = "CLOSE",
                            onActivate = {
                                atelierGuardOpen = false
                                settingsNote = "SAFETY GUARD CLOSED"
                            },
                        ),
                    )
                }
                add(
                    SettingsRowItem(
                        id = "hand_white",
                        section = "ACTIONS",
                        title = "HAND WHITE",
                        subtitle = "Lock screen immediately via hardware keyguard",
                        valueText = "LOCK",
                        onActivate = { lockdown.lockNow() },
                    ),
                )
                if (isDebuggable) {
                    add(
                        SettingsRowItem(
                            id = "exit_lockdown",
                            section = "ACTIONS",
                            title = "EXIT TO ANDROID",
                            subtitle = "Disarm lockdown cleanly (debug build)",
                            valueText = "DEBUG",
                            danger = true,
                            onActivate = { exitAndClear() },
                        ),
                    )
                }
            }
        }
    }

    private fun selectDesignTheme(theme: BhDesignTheme) {
        designTheme = theme
        atelierGuardOpen = false
        getSharedPreferences(PREFS_NAME, MODE_PRIVATE).edit().putString(KEY_UI_THEME, theme.id).apply()
    }

    private fun selectTtyPhosphor(phosphor: BhTtyPhosphor) {
        ttyPhosphor = phosphor
        getSharedPreferences(PREFS_NAME, MODE_PRIVATE).edit().putString(KEY_TTY_PHOSPHOR, phosphor.id).apply()
    }

    private fun toggleDarkMode() {
        darkMode = !darkMode
        getSharedPreferences(PREFS_NAME, MODE_PRIVATE).edit().putBoolean(KEY_DARK_MODE, darkMode).apply()
    }

    private fun toggleVeilMode() {
        veilMode = !veilMode
        getSharedPreferences(PREFS_NAME, MODE_PRIVATE).edit().putBoolean(KEY_VEIL_MODE, veilMode).apply()
    }

    private fun toggleTextDensity() {
        textDensity = if (textDensity == BhTextDensity.Compact) BhTextDensity.Comfort else BhTextDensity.Compact
        getSharedPreferences(PREFS_NAME, MODE_PRIVATE)
            .edit()
            .putBoolean(KEY_COMFORT_DENSITY, textDensity == BhTextDensity.Comfort)
            .apply()
    }

    private fun navigateHome() {
        screen = Screen.Home
        selectedIndex = 0
        atelierGuardOpen = false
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
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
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
        private const val PREFS_NAME = "bh_ui_prefs"
        private const val KEY_UI_THEME = "ui_theme"
        private const val KEY_TTY_PHOSPHOR = "tty_phosphor"
        private const val KEY_DARK_MODE = "dark_mode"
        private const val KEY_VEIL_MODE = "veil_mode"
        private const val KEY_COMFORT_DENSITY = "comfort_density"
        private const val MAX_NUMBER_LEN = 24
        private const val MAX_CMD_LEN = 80
    }
}
