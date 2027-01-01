package com.blackhand.os.phone

import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import android.telephony.TelephonyManager
import java.time.LocalTime
import java.time.format.DateTimeFormatter

data class StatusSnapshot(
    val signalBars: Int,
    val connected: Boolean,
    val signalLabel: String,
    val timeText: String,
    val batteryPercent: Int,
    val isCharging: Boolean,
)

/** Reads real device status (battery, signal bars, local time). Draws nothing. */
class PhoneStatus(private val context: Context) {
    private val timeFmt = DateTimeFormatter.ofPattern("HH:mm")

    fun read(): StatusSnapshot {
        val batteryIntent = context.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
        val level = batteryIntent?.getIntExtra(BatteryManager.EXTRA_LEVEL, -1) ?: -1
        val scale = batteryIntent?.getIntExtra(BatteryManager.EXTRA_SCALE, 100) ?: 100
        val pct = if (level >= 0 && scale > 0) ((level * 100) / scale).coerceIn(0, 100) else -1
        val status = batteryIntent?.getIntExtra(BatteryManager.EXTRA_STATUS, -1) ?: -1
        val charging = status == BatteryManager.BATTERY_STATUS_CHARGING ||
            status == BatteryManager.BATTERY_STATUS_FULL

        val tm = context.getSystemService(TelephonyManager::class.java)
        val rawOperator = tm?.networkOperatorName?.trim().orEmpty()
        val simAbsent = tm?.simState == TelephonyManager.SIM_STATE_ABSENT
        val bars = try {
            tm?.signalStrength?.level ?: if (rawOperator.isNotEmpty()) 3 else 0
        } catch (_: SecurityException) {
            if (rawOperator.isNotEmpty()) 3 else 0
        }
        val connected = !simAbsent && (rawOperator.isNotEmpty() || bars > 0)
        val label = when {
            rawOperator.isNotEmpty() -> rawOperator.uppercase().take(12)
            simAbsent -> "NO SIM"
            else -> ""
        }

        return StatusSnapshot(
            signalBars = bars.coerceIn(0, 4),
            connected = connected,
            signalLabel = label,
            timeText = LocalTime.now().format(timeFmt),
            batteryPercent = pct,
            isCharging = charging,
        )
    }
}
