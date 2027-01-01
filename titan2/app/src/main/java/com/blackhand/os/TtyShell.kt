package com.blackhand.os

import com.blackhand.os.lockdown.PermissionReport
import com.blackhand.os.phone.CallDirection
import com.blackhand.os.phone.ContactEntry
import com.blackhand.os.phone.RecentCall
import com.blackhand.os.phone.SmsThreadSummary
import com.blackhand.os.phone.StatusSnapshot
import com.blackhand.os.ui.BhTextDensity
import com.blackhand.os.ui.TtyLineStyle

interface TtyShellHost {
    val status: StatusSnapshot
    val permReport: PermissionReport
    val darkMode: Boolean
    val textDensity: BhTextDensity
    val isDeviceOwner: Boolean
    val isInLockTask: Boolean
    val missedCallsCount: Int
    val totalRecentCallsCount: Int
    val unreadSmsCount: Int
    val totalSmsThreadsCount: Int
    val cachedContacts: List<ContactEntry>

    fun log(text: String, style: TtyLineStyle)
    fun clearLog(banner: String)
    fun openPhone()
    fun placeCall(number: String): String?
    fun openMessages()
    fun openSmsCompose(address: String, prefillBody: String?)
    fun loadThreads(limit: Int): List<SmsThreadSummary>
    fun loadRecentCalls(limit: Int): List<RecentCall>
    fun openContacts()
    fun openCamera(): Boolean
    fun openSettings()
    fun lockNow(): Boolean
    fun toggleContrast()
    fun toggleDensity()
    fun regrantPermissions(): PermissionReport
    fun refreshAll()
}

/** Interprets BlackHand TTY shell commands cleanly outside MainActivity. */
object TtyShell {
    val COMMANDS = listOf(
        "help", "phone", "call", "sms", "inbox", "recents",
        "contacts", "dir", "ls", "whois", "cam", "settings",
        "white", "sysinfo", "status", "perms", "night", "density", "clear",
    )

    fun autocomplete(rawInput: String): List<String> {
        val prefix = rawInput.trim().lowercase()
        if (prefix.isEmpty() || prefix.contains(' ')) return emptyList()
        return COMMANDS.filter { it.startsWith(prefix) }
    }

    fun execute(raw: String, host: TtyShellHost) {
        val cmd = raw.trim()
        if (cmd.isEmpty()) return
        host.log("bh@titan:~$ $cmd", TtyLineStyle.Cmd)

        val parts = cmd.split(Regex("\\s+"))
        val head = parts[0].lowercase()
        val arg = parts.drop(1).joinToString(" ").trim()

        when (head) {
            "help", "?" -> {
                host.log("NAV    1:phone  2:sms  3:dir  4:cam  5:set  0:white", TtyLineStyle.Accent)
                host.log("COMMS  call <who> | sms <who> [text] | inbox | recents", TtyLineStyle.Dim)
                host.log("DIR    contacts | ls [q] | whois <q>", TtyLineStyle.Dim)
                host.log("SYS    sysinfo | perms | night | density | clear", TtyLineStyle.Dim)
            }
            "clear", "cls" -> {
                val s = host.status
                host.clearLog("tty1 cleared · ${s.dateText} ${s.timeText} · ${s.netTrafficLabel}")
            }
            "phone", "dial", "1" -> host.openPhone()
            "call" -> {
                if (arg.isEmpty()) {
                    host.openPhone()
                } else {
                    val match = host.cachedContacts.firstOrNull {
                        it.name.contains(arg, ignoreCase = true) || it.number.contains(arg)
                    }
                    val target = match?.number ?: arg
                    val label = if (match != null) "${match.name} (${match.number})" else target
                    host.log("dialling $label ...", TtyLineStyle.White)
                    val err = host.placeCall(target)
                    if (err != null) host.log("err: $err", TtyLineStyle.Danger)
                }
            }
            "sms", "msg", "messages", "2" -> {
                if (arg.isEmpty()) {
                    host.openMessages()
                } else {
                    val firstToken = parts[1]
                    val inlineBody = parts.drop(2).joinToString(" ").trim()
                    val match = host.cachedContacts.firstOrNull {
                        it.name.contains(firstToken, ignoreCase = true) || it.number.contains(firstToken)
                    }
                    val addr = match?.number ?: firstToken
                    host.openSmsCompose(addr, inlineBody.ifEmpty { null })
                }
            }
            "inbox" -> {
                val list = host.loadThreads(5)
                if (list.isEmpty()) {
                    host.log("inbox empty (0 threads)", TtyLineStyle.Muted)
                } else {
                    host.log("── INBOX (latest ${list.size}) ──", TtyLineStyle.Accent)
                    list.forEach { t ->
                        val tag = if (t.unreadCount > 0) "[${t.unreadCount} NEW]" else "[${t.timeLabel}]"
                        val style = if (t.unreadCount > 0) TtyLineStyle.White else TtyLineStyle.Dim
                        host.log("$tag ${t.displayName}: ${t.preview.take(36)}", style)
                    }
                }
            }
            "recents" -> {
                val list = host.loadRecentCalls(5)
                if (list.isEmpty()) {
                    host.log("no recent calls", TtyLineStyle.Muted)
                } else {
                    host.log("── RECENT CALLS (latest ${list.size}) ──", TtyLineStyle.Accent)
                    list.forEach { c ->
                        val sym = when (c.direction) {
                            CallDirection.Incoming -> "↙"
                            CallDirection.Outgoing -> "↗"
                            else -> "✕"
                        }
                        val style = if (c.missed) TtyLineStyle.Danger else TtyLineStyle.Dim
                        host.log("$sym ${c.displayName} · ${c.detail} · ${c.timeLabel}", style)
                    }
                }
            }
            "contacts", "dir", "3" -> {
                if (arg.isEmpty()) host.openContacts() else printContacts(arg, host)
            }
            "ls" -> printContacts(arg, host)
            "whois" -> {
                if (arg.isEmpty()) {
                    host.log("usage: whois <name or number>", TtyLineStyle.Muted)
                } else {
                    val contact = host.cachedContacts.firstOrNull {
                        it.name.contains(arg, ignoreCase = true) || it.number.contains(arg)
                    }
                    val lastCall = host.loadRecentCalls(30).firstOrNull {
                        it.displayName.contains(arg, ignoreCase = true) || it.number.contains(arg)
                    }
                    val lastSms = host.loadThreads(30).firstOrNull {
                        it.displayName.contains(arg, ignoreCase = true) || it.address.contains(arg)
                    }
                    if (contact == null && lastCall == null && lastSms == null) {
                        host.log("whois: no record for \"$arg\"", TtyLineStyle.Muted)
                    } else {
                        val who = contact?.name ?: lastCall?.displayName ?: lastSms?.displayName ?: arg
                        val num = contact?.number ?: lastCall?.number ?: lastSms?.address ?: "?"
                        host.log("── WHOIS: $who ──", TtyLineStyle.Accent)
                        host.log("num : $num", TtyLineStyle.White)
                        if (lastCall != null) {
                            host.log("call: ${lastCall.detail} (${lastCall.timeLabel})", TtyLineStyle.Dim)
                        }
                        if (lastSms != null) {
                            host.log("sms : [${lastSms.timeLabel}] ${lastSms.preview.take(36)}", TtyLineStyle.Dim)
                        }
                    }
                }
            }
            "cam", "camera", "4" -> {
                if (!host.openCamera()) host.log("camera not available", TtyLineStyle.Muted)
            }
            "set", "settings", "5" -> host.openSettings()
            "white", "lock", "0" -> {
                if (!host.lockNow()) host.log("white: requires Device Owner", TtyLineStyle.Danger)
            }
            "night", "day" -> {
                host.toggleContrast()
                host.log("contrast: ${if (host.darkMode) "PURE BLACK" else "CRT CHARCOAL"}", TtyLineStyle.Accent)
            }
            "density" -> {
                host.toggleDensity()
                host.log("text density: ${host.textDensity.name.uppercase()}", TtyLineStyle.Accent)
            }
            "perms" -> {
                val rep = host.regrantPermissions()
                val detail = if (rep.missing.isEmpty()) "ALL OK" else "MISSING: ${rep.missing.joinToString()}"
                val style = if (rep.missing.isEmpty()) TtyLineStyle.Accent else TtyLineStyle.Danger
                host.log("perms ${rep.granted}/${rep.total} · $detail", style)
            }
            "status", "sysinfo" -> {
                host.refreshAll()
                val s = host.status
                val p = host.permReport
                val owner = if (host.isDeviceOwner) "ACTIVE" else "OFF"
                val lock = if (host.isInLockTask) "LOCKED" else "UNLOCKED"
                val data = if (s.airplaneMode) "AIRPLANE" else if (s.dataActive) "DATA:ON" else "DATA:OFF"
                val pwr = if (s.isCharging) "CHG" else "BAT"
                host.log("── SYSINFO (${s.dateText} ${s.timeText}) ──", TtyLineStyle.Accent)
                host.log("security : DO=$owner · LOCK=$lock · PERM=${p.granted}/${p.total}", TtyLineStyle.White)
                host.log("radio    : ${s.signalLabel} (${s.signalBars}/4) · $data · ${s.netTrafficLabel}", TtyLineStyle.Dim)
                host.log("power    : ${s.batteryPercent}% ($pwr) · density=${host.textDensity.name.lowercase()}", TtyLineStyle.Dim)
                host.log("comms    : calls=${host.totalRecentCallsCount} (${host.missedCallsCount}m) · sms=${host.totalSmsThreadsCount} (${host.unreadSmsCount}u) · dir=${host.cachedContacts.size}", TtyLineStyle.Dim)
            }
            else -> {
                host.log("sh: $head: unknown command (type \"help\" or press Tab)", TtyLineStyle.Muted)
            }
        }
    }

    private fun printContacts(query: String, host: TtyShellHost) {
        val list = if (query.isBlank()) {
            host.cachedContacts.take(10)
        } else {
            host.cachedContacts.filter {
                it.name.contains(query, ignoreCase = true) || it.number.contains(query)
            }.take(10)
        }
        if (list.isEmpty()) {
            host.log(if (query.isBlank()) "no contacts found" else "no contacts matching \"$query\"", TtyLineStyle.Muted)
        } else {
            host.log("── CONTACTS (${list.size}/${host.cachedContacts.size}) ──", TtyLineStyle.Accent)
            list.forEachIndexed { i, c ->
                host.log("%02d %-14s %s".format(i + 1, c.name.take(14), c.number), TtyLineStyle.Dim)
            }
        }
    }
}
