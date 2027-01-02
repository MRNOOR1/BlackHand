package com.blackhand.os

import com.blackhand.os.lockdown.PermissionReport
import com.blackhand.os.phone.CallDirection
import com.blackhand.os.phone.ContactEntry
import com.blackhand.os.phone.RecentCall
import com.blackhand.os.phone.SmsThreadSummary
import com.blackhand.os.phone.StatusSnapshot
import com.blackhand.os.ui.BhDesignTheme
import com.blackhand.os.ui.BhTextDensity
import com.blackhand.os.ui.BhTtyPhosphor
import com.blackhand.os.ui.TtyLineStyle

interface TtyShellHost {
    val status: StatusSnapshot
    val permReport: PermissionReport
    val designTheme: BhDesignTheme
    val ttyPhosphor: BhTtyPhosphor
    val darkMode: Boolean
    val veilMode: Boolean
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
    fun setDesignTheme(theme: BhDesignTheme)
    fun setTtyPhosphor(phosphor: BhTtyPhosphor)
    fun toggleContrast()
    fun toggleVeil()
    fun toggleDensity()
    fun regrantPermissions(): PermissionReport
    fun refreshAll()
}

/** Interprets BlackHand TTY shell commands cleanly outside MainActivity. */
object TtyShell {
    val COMMANDS = listOf(
        "help", "phone", "call", "sms", "inbox", "recents",
        "contacts", "dir", "ls", "whois", "cam", "settings",
        "theme", "phos", "veil", "white", "sysinfo", "status",
        "perms", "night", "density", "clear",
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
                host.log("── NAV ── 1:phone  2:sms  3:contacts  4:cam  5:set", TtyLineStyle.Accent)
                host.log("  call <num|name>      dial number or contact", TtyLineStyle.Dim)
                host.log("  sms <who> [text]     open SMS compose", TtyLineStyle.Dim)
                host.log("  inbox / recents      inline SMS & call history", TtyLineStyle.Dim)
                host.log("  ls [q] / whois <q>   search contacts", TtyLineStyle.Dim)
                host.log("  theme [1-4|name]     classic | tty | monolith | atelier", TtyLineStyle.Dim)
                host.log("  phos [green|amber|ice]  TTY phosphor tint", TtyLineStyle.Dim)
                host.log("  veil / night / density / sysinfo / perms / white / clear", TtyLineStyle.Muted)
            }

            "phone", "dial", "tel", "1" -> host.openPhone()

            "call" -> {
                if (arg.isEmpty()) {
                    host.openPhone()
                } else {
                    val number = resolveTarget(arg, host)
                    if (number == null) {
                        host.log("call: no contact or number matching \"$arg\"", TtyLineStyle.Danger)
                    } else {
                        val err = host.placeCall(number)
                        if (err != null) {
                            host.log("call: $err", TtyLineStyle.Danger)
                        } else {
                            host.log("dialing $number ...", TtyLineStyle.Accent)
                        }
                    }
                }
            }

            "sms", "msg", "2" -> {
                if (arg.isEmpty()) {
                    host.openMessages()
                } else {
                    val targetToken = parts.getOrNull(1).orEmpty()
                    val body = parts.drop(2).joinToString(" ").trim().ifEmpty { null }
                    val number = resolveTarget(targetToken, host)
                    if (number == null) {
                        host.log("sms: no contact or number matching \"$targetToken\"", TtyLineStyle.Danger)
                    } else {
                        host.openSmsCompose(number, body)
                    }
                }
            }

            "inbox" -> {
                val threads = host.loadThreads(8)
                if (threads.isEmpty()) {
                    host.log("inbox empty", TtyLineStyle.Muted)
                } else {
                    host.log("── SMS INBOX (${threads.size}) ──", TtyLineStyle.Accent)
                    threads.forEach { t ->
                        val mark = if (t.unreadCount > 0) "●" else " "
                        val who = if (host.veilMode) maskText(t.displayName) else t.displayName
                        val prev = if (host.veilMode) "(VEIL)" else t.preview.take(28)
                        host.log("$mark ${who.take(12).padEnd(12)} ${t.timeLabel.padEnd(5)} $prev", TtyLineStyle.Dim)
                    }
                }
            }

            "recents" -> {
                val calls = host.loadRecentCalls(8)
                if (calls.isEmpty()) {
                    host.log("no recent calls", TtyLineStyle.Muted)
                } else {
                    host.log("── RECENT CALLS (${calls.size}) ──", TtyLineStyle.Accent)
                    calls.forEach { c ->
                        val arrow = when (c.direction) {
                            CallDirection.Incoming -> "↙"
                            CallDirection.Outgoing -> "↗"
                            CallDirection.Missed -> "✕"
                            CallDirection.Rejected -> "✕"
                            CallDirection.Blocked -> "⊘"
                        }
                        val who = if (host.veilMode) maskText(c.displayName) else c.displayName
                        host.log("$arrow ${who.take(14).padEnd(14)} ${c.detail.padEnd(7)} ${c.timeLabel}", TtyLineStyle.Dim)
                    }
                }
            }

            "contacts", "dir", "3" -> host.openContacts()

            "ls" -> printContacts(arg, host)

            "whois" -> {
                if (arg.isEmpty()) {
                    host.log("usage: whois <name|number>", TtyLineStyle.Muted)
                } else {
                    printContacts(arg, host)
                }
            }

            "cam", "camera", "4" -> {
                if (!host.openCamera()) {
                    host.log("cam: no camera app available", TtyLineStyle.Danger)
                }
            }

            "set", "settings", "5" -> host.openSettings()

            "theme" -> {
                val next = when (arg.lowercase()) {
                    "" -> host.designTheme.next()
                    "1", "01", "classic" -> BhDesignTheme.Classic
                    "2", "02", "tty" -> BhDesignTheme.Tty
                    "3", "03", "monolith", "silent" -> BhDesignTheme.Monolith
                    "4", "04", "atelier", "atelier66" -> BhDesignTheme.Atelier
                    else -> {
                        host.log("theme: choose classic | tty | monolith | atelier", TtyLineStyle.Danger)
                        return
                    }
                }
                host.setDesignTheme(next)
                host.log("theme -> ${next.code} ${next.shortName}", TtyLineStyle.Accent)
            }

            "phos", "phosphor", "color" -> {
                val next = when (arg.lowercase()) {
                    "" -> host.ttyPhosphor.next()
                    "green", "p31" -> BhTtyPhosphor.Green
                    "amber", "vt220" -> BhTtyPhosphor.Amber
                    "ice", "white" -> BhTtyPhosphor.Ice
                    else -> {
                        host.log("phos: choose green | amber | ice", TtyLineStyle.Danger)
                        return
                    }
                }
                host.setTtyPhosphor(next)
                host.log("phosphor -> ${next.label}", TtyLineStyle.Accent)
            }

            "veil" -> {
                host.toggleVeil()
                host.log("veil privacy -> ${if (host.veilMode) "ON" else "OFF"}", TtyLineStyle.Accent)
            }

            "white", "lock", "0" -> {
                if (!host.lockNow()) {
                    host.log("white: requires Device Owner", TtyLineStyle.Danger)
                }
            }

            "night" -> {
                host.toggleContrast()
                host.log("night amoled -> ${if (host.darkMode) "ON" else "OFF"}", TtyLineStyle.Accent)
            }

            "density" -> {
                host.toggleDensity()
                host.log("density -> ${host.textDensity.name.uppercase()}", TtyLineStyle.Accent)
            }

            "perms" -> {
                val rep = host.regrantPermissions()
                if (rep.missing.isEmpty()) {
                    host.log("perms ok: ${rep.granted}/${rep.total} bound", TtyLineStyle.Accent)
                } else {
                    host.log("perms missing (${rep.granted}/${rep.total}): ${rep.missing.joinToString()}", TtyLineStyle.Danger)
                }
            }

            "sysinfo", "status" -> {
                host.refreshAll()
                val s = host.status
                host.log("── BLACKHAND SYSINFO ──", TtyLineStyle.Accent)
                host.log("THEME : ${host.designTheme.code} ${host.designTheme.shortName} · ${host.ttyPhosphor.label}", TtyLineStyle.White)
                host.log("POST  : DO:${if (host.isDeviceOwner) "ON" else "OFF"} · LOCK:${if (host.isInLockTask) "ON" else "OFF"} · VEIL:${if (host.veilMode) "ON" else "OFF"}", TtyLineStyle.Dim)
                host.log("RADIO : ${s.signalLabel} (${s.signalBars}/4) · ${s.netTrafficLabel}", TtyLineStyle.Dim)
                host.log("POWER : ${s.batteryPercent}% ${if (s.isCharging) "CHG" else "BAT"} · ${s.dateText} ${s.timeText}", TtyLineStyle.Dim)
                host.log("COMMS : TEL:${host.missedCallsCount}m/${host.totalRecentCallsCount} · SMS:${host.unreadSmsCount}u/${host.totalSmsThreadsCount} · DIR:${host.cachedContacts.size}", TtyLineStyle.Dim)
            }

            "clear", "cls" -> host.clearLog("tty1 cleared — ${host.status.netTrafficLabel}")

            else -> host.log("sh: $head: unknown command (try \"help\")", TtyLineStyle.Muted)
        }
    }

    private fun resolveTarget(query: String, host: TtyShellHost): String? {
        val digits = query.filter { it.isDigit() || it == '+' || it == '*' || it == '#' }
        if (digits.length >= 3 && digits.length >= query.length - 2) return digits
        val match = host.cachedContacts.firstOrNull {
            it.name.contains(query, ignoreCase = true) || it.number.contains(query, ignoreCase = true)
        }
        return match?.number
    }

    private fun maskText(s: String): String = s.split(" ").joinToString(" ") { part ->
        if (part.length <= 1) part else part.first() + "▪".repeat((part.length - 1).coerceAtLeast(2))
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
                val name = if (host.veilMode) maskText(c.name) else c.name
                val num = if (host.veilMode) "••••••••" else c.number
                host.log("%02d %-14s %s".format(i + 1, name.take(14), num), TtyLineStyle.Dim)
            }
        }
    }
}
