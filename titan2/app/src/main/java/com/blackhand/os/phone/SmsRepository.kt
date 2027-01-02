package com.blackhand.os.phone

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.provider.Telephony
import android.telephony.SmsManager
import androidx.core.content.ContextCompat
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale

data class SmsThreadSummary(
    val threadId: Long,
    val address: String,
    val displayName: String,
    val preview: String,
    val unreadCount: Int,
    val timeLabel: String,
    val timestampMs: Long,
    val draftPreview: String = "",
)

data class SmsMessageItem(
    val id: String,
    val body: String,
    val mine: Boolean,
    val timestampMs: Long,
    val timeLabel: String,
    val dayLabel: String,
)

/** Reads Android's SMS store, persists local drafts, and sends texts via SmsManager. Draws nothing. */
class SmsRepository(
    private val context: Context,
    private val contacts: ContactsLookup,
) {
    private val draftPrefs = context.getSharedPreferences("bh_sms_drafts", Context.MODE_PRIVATE)
    private val timeFmt = DateTimeFormatter.ofPattern("HH:mm")
    private val dayFmt = DateTimeFormatter.ofPattern("dd MMM", Locale.US)

    fun hasReadPermission(): Boolean =
        ContextCompat.checkSelfPermission(context, Manifest.permission.READ_SMS) ==
            PackageManager.PERMISSION_GRANTED

    fun hasSendPermission(): Boolean =
        ContextCompat.checkSelfPermission(context, Manifest.permission.SEND_SMS) ==
            PackageManager.PERMISSION_GRANTED

    fun loadThreads(limit: Int = 40): List<SmsThreadSummary> {
        if (!hasReadPermission()) return emptyList()
        val byKey = LinkedHashMap<String, SmsThreadSummary>()
        val nameCache = HashMap<String, String>()
        val nowDay = LocalDate.now()
        try {
            context.contentResolver.query(
                Telephony.Sms.CONTENT_URI,
                arrayOf(
                    Telephony.Sms.THREAD_ID,
                    Telephony.Sms.ADDRESS,
                    Telephony.Sms.BODY,
                    Telephony.Sms.DATE,
                    Telephony.Sms.READ,
                    Telephony.Sms.TYPE,
                ),
                null,
                null,
                "${Telephony.Sms.DATE} DESC",
            )?.use { cursor ->
                val tidCol = cursor.getColumnIndex(Telephony.Sms.THREAD_ID)
                val addrCol = cursor.getColumnIndex(Telephony.Sms.ADDRESS)
                val bodyCol = cursor.getColumnIndex(Telephony.Sms.BODY)
                val dateCol = cursor.getColumnIndex(Telephony.Sms.DATE)
                val readCol = cursor.getColumnIndex(Telephony.Sms.READ)
                val typeCol = cursor.getColumnIndex(Telephony.Sms.TYPE)

                while (cursor.moveToNext()) {
                    val addr = if (addrCol >= 0) cursor.getString(addrCol)?.trim().orEmpty() else ""
                    if (addr.isEmpty()) continue
                    val tid = if (tidCol >= 0) cursor.getLong(tidCol) else -1L
                    val body = if (bodyCol >= 0) cursor.getString(bodyCol)?.replace('\n', ' ')?.trim().orEmpty() else ""
                    val ts = if (dateCol >= 0) cursor.getLong(dateCol) else 0L
                    val isRead = if (readCol >= 0) cursor.getInt(readCol) != 0 else true
                    val type = if (typeCol >= 0) cursor.getInt(typeCol) else Telephony.Sms.MESSAGE_TYPE_INBOX
                    val isUnreadInbox = !isRead && type == Telephony.Sms.MESSAGE_TYPE_INBOX

                    val key = if (tid > 0) "t:$tid" else "a:$addr"
                    val existing = byKey[key]
                    if (existing == null) {
                        if (byKey.size >= limit) continue
                        val name = nameCache.getOrPut(addr) { contacts.displayNameFor(addr) ?: addr }
                        val dt = Instant.ofEpochMilli(ts).atZone(ZoneId.systemDefault())
                        val label = if (dt.toLocalDate() == nowDay) {
                            dt.format(timeFmt)
                        } else {
                            dt.format(dayFmt).uppercase(Locale.US)
                        }
                        val draft = loadDraft(addr).replace('\n', ' ').trim()
                        byKey[key] = SmsThreadSummary(
                            threadId = tid,
                            address = addr,
                            displayName = name,
                            preview = body,
                            unreadCount = if (isUnreadInbox) 1 else 0,
                            timeLabel = label,
                            timestampMs = ts,
                            draftPreview = draft,
                        )
                    } else if (isUnreadInbox) {
                        byKey[key] = existing.copy(unreadCount = existing.unreadCount + 1)
                    }
                }
            }
        } catch (_: Exception) {
            return emptyList()
        }
        return byKey.values.toList()
    }

    fun loadMessages(address: String, threadId: Long? = null, limit: Int = 80): List<SmsMessageItem> {
        if (!hasReadPermission() || address.isBlank()) return emptyList()
        val results = mutableListOf<SmsMessageItem>()
        val today = LocalDate.now()
        val yesterday = today.minusDays(1)
        val selection = if (threadId != null && threadId > 0) {
            "${Telephony.Sms.THREAD_ID} = ?"
        } else {
            "${Telephony.Sms.ADDRESS} = ?"
        }
        val args = arrayOf(if (threadId != null && threadId > 0) threadId.toString() else address)
        try {
            context.contentResolver.query(
                Telephony.Sms.CONTENT_URI,
                arrayOf(
                    Telephony.Sms._ID,
                    Telephony.Sms.BODY,
                    Telephony.Sms.TYPE,
                    Telephony.Sms.DATE,
                ),
                selection,
                args,
                "${Telephony.Sms.DATE} ASC",
            )?.use { cursor ->
                val idCol = cursor.getColumnIndex(Telephony.Sms._ID)
                val bodyCol = cursor.getColumnIndex(Telephony.Sms.BODY)
                val typeCol = cursor.getColumnIndex(Telephony.Sms.TYPE)
                val dateCol = cursor.getColumnIndex(Telephony.Sms.DATE)
                while (cursor.moveToNext()) {
                    val id = if (idCol >= 0) cursor.getString(idCol).orEmpty() else results.size.toString()
                    val body = if (bodyCol >= 0) cursor.getString(bodyCol).orEmpty() else ""
                    val type = if (typeCol >= 0) cursor.getInt(typeCol) else Telephony.Sms.MESSAGE_TYPE_INBOX
                    val ts = if (dateCol >= 0) cursor.getLong(dateCol) else 0L
                    val dt = Instant.ofEpochMilli(ts).atZone(ZoneId.systemDefault())
                    val day = when (dt.toLocalDate()) {
                        today -> "TODAY"
                        yesterday -> "YESTERDAY"
                        else -> dt.format(dayFmt).uppercase(Locale.US)
                    }
                    results.add(
                        SmsMessageItem(
                            id = id,
                            body = body,
                            mine = type != Telephony.Sms.MESSAGE_TYPE_INBOX,
                            timestampMs = ts,
                            timeLabel = dt.format(timeFmt),
                            dayLabel = day,
                        )
                    )
                }
            }
        } catch (_: Exception) {
            return emptyList()
        }
        return if (results.size > limit) results.takeLast(limit) else results
    }

    fun unreadTotal(): Int = loadThreads(30).sumOf { it.unreadCount }

    /** Sends an SMS via Android's SmsManager (multipart supported). Returns null on success or an error label. */
    fun sendText(address: String, body: String): String? {
        val to = address.trim()
        val msg = body.trim()
        if (to.isEmpty()) return "NO RECIPIENT"
        if (msg.isEmpty()) return "EMPTY MESSAGE"
        if (!hasSendPermission()) return "NO SMS PERMISSION"
        return try {
            val smsManager = context.getSystemService(SmsManager::class.java)
            val parts = smsManager.divideMessage(msg)
            if (parts.size > 1) {
                smsManager.sendMultipartTextMessage(to, null, parts, null, null)
            } else {
                smsManager.sendTextMessage(to, null, msg, null, null)
            }
            saveDraft(to, "")
            null
        } catch (_: Exception) {
            "NOT SENT"
        }
    }

    fun loadDraft(address: String): String =
        draftPrefs.getString(draftKey(address), "").orEmpty()

    fun saveDraft(address: String, body: String) {
        if (address.isBlank()) return
        val editor = draftPrefs.edit()
        if (body.isEmpty()) editor.remove(draftKey(address)) else editor.putString(draftKey(address), body)
        editor.commit()
    }

    private fun draftKey(address: String) = "draft:${address.trim()}"
}
