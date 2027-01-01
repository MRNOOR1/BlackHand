package com.blackhand.os

import android.content.Context
import android.os.Handler
import android.os.Looper

class BootGuard(context: Context) {
    // Device Encrypted (DE) storage: readable immediately on boot even before
    // credential-encrypted user storage unlocks.
    private val prefs = context
        .createDeviceProtectedStorageContext()
        .getSharedPreferences("bh_boot_guard", Context.MODE_PRIVATE)

    private val handler = Handler(Looper.getMainLooper())

    private val resetRunnable = Runnable {
        prefs.edit().putInt(KEY_COUNT, 0).putLong(KEY_WINDOW_START, 0L).commit()
    }

    /** Call at the very top of MainActivity.onCreate(). Returns true if we're in a crash loop. */
    fun recordStartAndCheckTrip(): Boolean {
        val now = System.currentTimeMillis()
        val windowStart = prefs.getLong(KEY_WINDOW_START, 0L)
        val count = prefs.getInt(KEY_COUNT, 0)

        val withinWindow = windowStart > 0L && now >= windowStart && (now - windowStart) < WINDOW_MS
        val newCount = if (withinWindow) count + 1 else 1
        val newStart = if (withinWindow) windowStart else now

        // Use commit() (synchronous), NOT apply() — if the app crashes 50ms later,
        // an async apply() may never hit disk and the breaker won't trip.
        prefs.edit()
            .putInt(KEY_COUNT, newCount)
            .putLong(KEY_WINDOW_START, newStart)
            .commit()

        if (newCount >= MAX_ATTEMPTS) return true

        // If the app stays alive for 10s, startup succeeded -> reset the counter.
        handler.removeCallbacks(resetRunnable)
        handler.postDelayed(resetRunnable, STABLE_MS)
        return false
    }

    fun clearBreaker() {
        handler.removeCallbacks(resetRunnable)
        prefs.edit().putInt(KEY_COUNT, 0).putLong(KEY_WINDOW_START, 0L).commit()
    }

    companion object {
        private const val KEY_COUNT = "crash_count"
        private const val KEY_WINDOW_START = "window_start_ms"
        private const val MAX_ATTEMPTS = 3
        private const val WINDOW_MS = 60_000L
        private const val STABLE_MS = 10_000L
    }
}
