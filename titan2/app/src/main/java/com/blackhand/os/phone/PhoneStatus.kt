package com.blackhand.os.phone

import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.net.TrafficStats
import android.os.BatteryManager
import android.provider.Settings
import android.telephony.TelephonyManager
import java.time.LocalDate
import java.time.LocalTime
import java.time.format.DateTimeFormatter
import java.util.Locale

data class StatusSnapshot(
    val signalBars: Int,
    val connected: Boolean,
    val signalLabel: String,
    val timeText: String,
    val dateText: String,
    val batteryPercent: Int,
    val isCharging: Boolean,
    val airplaneMode: Boolean,
    val dataActive: Boolean,
    val netTrafficLabel: String,
)

/** Reads real device status (battery, signal, carrier, clock, traffic). Draws nothing. */
class PhoneStatus(private val context: Context) {
    private val timeFmt = DateTimeFormatter.ofPattern("HH:mm")
    private val dateFmt = DateTimeFormatter.ofPattern("EEE dd MMM", Locale.US)

    private val baselineRx: Long = TrafficStats.getTotalRxBytes().coerceAtLeast(0L)
    private val baselineTx: Long = TrafficStats.getTotalTxBytes().coerceAtLeast(0L)

    fun read(): StatusSnapshot {
        val batteryIntent = context.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
        val level = batteryIntent?.getIntExtra(BatteryManager.EXTRA_LEVEL, -1) ?: -1
        val scale = batteryIntent?.getIntExtra(BatteryManager.EXTRA_SCALE, 100) ?: 100
        val pct = if (level >= 0 && scale > 0) ((level * 100) / scale).coerceIn(0, 100) else -1
        val batStatus = batteryIntent?.getIntExtra(BatteryManager.EXTRA_STATUS, -1) ?: -1
        val charging = batStatus == BatteryManager.BATTERY_STATUS_CHARGING ||
            batStatus == BatteryManager.BATTERY_STATUS_FULL

        val airplane = try {
            Settings.Global.getInt(context.contentResolver, Settings.Global.AIRPLANE_MODE_ON, 0) != 0
        } catch (_: Exception) {
            false
        }

        val tm = context.getSystemService(TelephonyManager::class.java)
        val rawOperator = tm?.networkOperatorName?.trim().orEmpty()
        val simAbsent = tm?.simState == TelephonyManager.SIM_STATE_ABSENT
        val bars = try {
            tm?.signalStrength?.level ?: if (rawOperator.isNotEmpty()) 3 else 0
        } catch (_: SecurityException) {
            if (rawOperator.isNotEmpty()) 3 else 0
        }
        val dataActive = try {
            tm?.dataState == TelephonyManager.DATA_CONNECTED
        } catch (_: SecurityException) {
            false
        }

        val connected = !airplane && !simAbsent && (rawOperator.isNotEmpty() || bars > 0)
        val label = when {
            airplane -> "AIRPLANE"
            rawOperator.isNotEmpty() -> rawOperator.uppercase(Locale.US).take(10)
            simAbsent -> "NO SIM"
            else -> "NO SVC"
        }

        val rx = (TrafficStats.getTotalRxBytes() - baselineRx).coerceAtLeast(0L)
        val tx = (TrafficStats.getTotalTxBytes() - baselineTx).coerceAtLeast(0L)
        val total = rx + tx
        val netLabel = when {
            airplane -> "AIRGAP"
            total == 0L -> "NET:0B"
            else -> "NET:${formatBytes(total)}"
        }

        return StatusSnapshot(
            signalBars = if (airplane) 0 else bars.coerceIn(0, 4),
            connected = connected,
            signalLabel = label,
            timeText = LocalTime.now().format(timeFmt),
            dateText = LocalDate.now().format(dateFmt).uppercase(Locale.US),
            batteryPercent = pct,
            isCharging = charging,
            airplaneMode = airplane,
            dataActive = dataActive,
            netTrafficLabel = netLabel,
        )
    }

    private fun formatBytes(bytes: Long): String = when {
        bytes < 1024L -> "${bytes}B"
        bytes < 1024L * 1024L -> "${bytes / 1024L}K"
        else -> String.format(Locale.US, "%.1fM", bytes / (1024.0 * 1024.0))
    }
}
