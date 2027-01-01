package com.blackhand.os.phone

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Bundle
import android.provider.CallLog
import android.telecom.TelecomManager
import androidx.core.content.ContextCompat
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale

enum class CallDirection {
    Incoming,
    Outgoing,
    Missed,
    Rejected,
    Blocked,
}

data class RecentCall(
    val id: String,
    val number: String,
    val displayName: String,
    val direction: CallDirection,
    val durationLabel: String,
    val timeLabel: String,
    val detail: String,
    val missed: Boolean,
    val timestampMs: Long,
)

/** Reads Android's CallLog and places calls via TelecomManager. Draws nothing. */
class CallRepository(
    private val context: Context,
    private val contacts: ContactsLookup,
) {
    private val prefs = context.getSharedPreferences("bh_phone_seen", Context.MODE_PRIVATE)
    private val timeFmt = DateTimeFormatter.ofPattern("HH:mm")
    private val dayFmt = DateTimeFormatter.ofPattern("dd MMM", Locale.US)

    fun hasLogPermission(): Boolean =
        ContextCompat.checkSelfPermission(context, Manifest.permission.READ_CALL_LOG) ==
            PackageManager.PERMISSION_GRANTED

    fun hasCallPermission(): Boolean =
        ContextCompat.checkSelfPermission(context, Manifest.permission.CALL_PHONE) ==
            PackageManager.PERMISSION_GRANTED

    fun loadRecent(limit: Int = 30): List<RecentCall> {
        if (!hasLogPermission()) return emptyList()
        val results = mutableListOf<RecentCall>()
        val nameCache = HashMap<String, String>()
        val today = LocalDate.now()
        try {
            context.contentResolver.query(
                CallLog.Calls.CONTENT_URI,
                arrayOf(
                    CallLog.Calls._ID,
                    CallLog.Calls.NUMBER,
                    CallLog.Calls.CACHED_NAME,
                    CallLog.Calls.TYPE,
                    CallLog.Calls.DURATION,
                    CallLog.Calls.DATE,
                ),
                null,
                null,
                "${CallLog.Calls.DATE} DESC",
            )?.use { cursor ->
                val idCol = cursor.getColumnIndex(CallLog.Calls._ID)
                val numCol = cursor.getColumnIndex(CallLog.Calls.NUMBER)
                val nameCol = cursor.getColumnIndex(CallLog.Calls.CACHED_NAME)
                val typeCol = cursor.getColumnIndex(CallLog.Calls.TYPE)
                val durCol = cursor.getColumnIndex(CallLog.Calls.DURATION)
                val dateCol = cursor.getColumnIndex(CallLog.Calls.DATE)

                while (cursor.moveToNext() && results.size < limit) {
                    val id = if (idCol >= 0) cursor.getString(idCol).orEmpty() else results.size.toString()
                    val num = if (numCol >= 0) cursor.getString(numCol)?.trim().orEmpty() else ""
                    if (num.isEmpty()) continue
                    val cached = if (nameCol >= 0) cursor.getString(nameCol)?.trim().orEmpty() else ""
                    val resolvedName = cached.ifEmpty {
                        nameCache.getOrPut(num) { contacts.displayNameFor(num) ?: num }
                    }
                    val type = if (typeCol >= 0) cursor.getInt(typeCol) else CallLog.Calls.INCOMING_TYPE
                    val durSec = if (durCol >= 0) cursor.getLong(durCol).coerceAtLeast(0L) else 0L
                    val ts = if (dateCol >= 0) cursor.getLong(dateCol) else 0L

                    val direction = when (type) {
                        CallLog.Calls.MISSED_TYPE -> CallDirection.Missed
                        CallLog.Calls.REJECTED_TYPE -> CallDirection.Rejected
                        CallLog.Calls.BLOCKED_TYPE -> CallDirection.Blocked
                        CallLog.Calls.OUTGOING_TYPE -> CallDirection.Outgoing
                        else -> CallDirection.Incoming
                    }
                    val missed = direction == CallDirection.Missed
                    val durStr = if (durSec > 0) formatDur(durSec) else "0:00"
                    val detail = when (direction) {
                        CallDirection.Missed -> "MISSED"
                        CallDirection.Rejected -> "REJECTED"
                        CallDirection.Blocked -> "BLOCKED"
                        CallDirection.Outgoing -> "OUT $durStr"
                        CallDirection.Incoming -> "IN $durStr"
                    }
                    val dt = Instant.ofEpochMilli(ts).atZone(ZoneId.systemDefault())
                    val timeLabel = if (dt.toLocalDate() == today) {
                        dt.format(timeFmt)
                    } else {
                        dt.format(dayFmt).uppercase(Locale.US)
                    }
                    results.add(
                        RecentCall(
                            id = id,
                            number = num,
                            displayName = resolvedName,
                            direction = direction,
                            durationLabel = durStr,
                            timeLabel = timeLabel,
                            detail = detail,
                            missed = missed,
                            timestampMs = ts,
                        )
                    )
                }
            }
        } catch (_: Exception) {
            return emptyList()
        }
        return results
    }

    fun missedBadgeCount(): Int {
        val seen = prefs.getLong(KEY_CALLS_SEEN, 0L)
        return loadRecent(20).count { it.missed && it.timestampMs > seen }
    }

    fun markMissedSeen(recent: List<RecentCall>) {
        val newest = recent.filter { it.missed }.maxOfOrNull { it.timestampMs } ?: return
        val prev = prefs.getLong(KEY_CALLS_SEEN, 0L)
        if (newest > prev) {
            prefs.edit().putLong(KEY_CALLS_SEEN, newest).apply()
        }
    }

    /** Places a call via TelecomManager (never reformatting the number). Falls back to ACTION_DIAL. */
    @SuppressLint("MissingPermission")
    fun placeCall(rawNumber: String): String? {
        val trimmed = rawNumber.trim()
        if (trimmed.isEmpty()) return "NO NUMBER"
        val uri = Uri.fromParts("tel", trimmed, null)
        return try {
            if (hasCallPermission()) {
                val tm = context.getSystemService(TelecomManager::class.java)
                tm.placeCall(uri, Bundle())
                null
            } else {
                val intent = Intent(Intent.ACTION_DIAL, uri).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                context.startActivity(intent)
                null
            }
        } catch (_: Exception) {
            try {
                val intent = Intent(Intent.ACTION_DIAL, uri).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                context.startActivity(intent)
                null
            } catch (_: Exception) {
                "CALL FAILED"
            }
        }
    }

    private fun formatDur(secs: Long): String = "${secs / 60}:${"%02d".format(secs % 60)}"

    companion object {
        private const val KEY_CALLS_SEEN = "calls_seen_ms"
    }
}
