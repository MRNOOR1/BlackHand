package com.blackhand.os

import android.content.pm.ApplicationInfo
import android.graphics.Color
import android.graphics.Typeface
import android.os.Bundle
import android.view.Gravity
import android.view.KeyEvent
import android.widget.Button
import android.widget.LinearLayout
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat

class MainActivity : AppCompatActivity() {

    private lateinit var bootGuard: BootGuard
    private lateinit var lockdown: LockdownManager
    private var statusText: TextView? = null
    private var showingRecoveryUi = false
    private var statusHeader = ""

    private val isDebuggable: Boolean
        get() = (applicationInfo.flags and ApplicationInfo.FLAG_DEBUGGABLE) != 0

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        bootGuard = BootGuard(this)
        lockdown = LockdownManager(this)

        val tripped = savedInstanceState == null && bootGuard.recordStartAndCheckTrip()
        if (tripped) {
            lockdown.armed = false
        }

        if (!lockdown.armed) {
            showingRecoveryUi = true
            showRecoveryUi(tripped)
            hideSystemBars()
            return
        }

        NativeBridge.load()
        showBlackHandUi(NativeBridge.ping())
        hideSystemBars()
    }

    override fun onResume() {
        super.onResume()
        lockdown.engage(this) // no-op if !armed or !isDeviceOwner()
    }

    private fun showRecoveryUi(tripped: Boolean) {
        val bg = Color.parseColor("#050504")
        val amber = Color.parseColor("#FAC775")
        val header = if (tripped) {
            "RECOVERY MODE — 3 CRASHES IN 60s"
        } else {
            "LOCKDOWN DISARMED — UNLOCKED"
        }

        val container = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            setBackgroundColor(bg)
            setPadding(48, 48, 48, 48)
        }

        val title = TextView(this).apply {
            setTextColor(amber)
            typeface = Typeface.MONOSPACE
            textSize = 20f
            gravity = Gravity.CENTER
            text = header
            setPadding(0, 0, 0, 48)
        }

        val rearmButton = Button(this).apply {
            text = "[RE-ARM] (R)"
            typeface = Typeface.MONOSPACE
            setTextColor(bg)
            setBackgroundColor(amber)
            setOnClickListener { rearmAndRestart() }
        }

        val exitButton = Button(this).apply {
            text = "[EXIT TO ANDROID] (E)"
            typeface = Typeface.MONOSPACE
            setTextColor(amber)
            setBackgroundColor(Color.parseColor("#1A1814"))
            setOnClickListener { exitAndClear() }
        }

        val buttonParams = LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT,
            LinearLayout.LayoutParams.WRAP_CONTENT
        ).apply {
            topMargin = 24
        }

        container.addView(title)
        container.addView(rearmButton, buttonParams)
        container.addView(exitButton, buttonParams)
        setContentView(container)
    }

    private fun showBlackHandUi(pong: String) {
        statusHeader = if (!lockdown.isDeviceOwner()) {
            "$pong | NOT DEVICE OWNER"
        } else {
            "$pong | LOCK TASK ACTIVE"
        }

        val text = TextView(this).apply {
            setBackgroundColor(Color.parseColor("#050504"))
            setTextColor(Color.parseColor("#FAC775"))
            typeface = Typeface.MONOSPACE
            textSize = 20f
            gravity = Gravity.CENTER
            text = if (isDebuggable && lockdown.isDeviceOwner()) {
                "$statusHeader\nPress X to exit (debug)"
            } else {
                statusHeader
            }
        }
        statusText = text
        val apps = PhoneApps(this)
        setContentView(LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            setBackgroundColor(Color.parseColor("#050504"))
            addView(text)
            addView(row("PHONE (P)") { apps.open(apps.dialer) })
            addView(row("MESSAGES (M)") { apps.open(apps.messages) })
            addView(row("CAMERA (C)") { apps.open(apps.camera) })
        })
    }

    private fun row(label: String, onClick: () -> Unit) = Button(this).apply {
        text = label
        setOnClickListener { onClick() }
    }

    private fun hideSystemBars() {
        WindowInsetsControllerCompat(window, window.decorView).apply {
            hide(WindowInsetsCompat.Type.systemBars())
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (event.action == KeyEvent.ACTION_DOWN) {
            if (showingRecoveryUi) {
                if (event.repeatCount == 0) {
                    when (event.keyCode) {
                        KeyEvent.KEYCODE_R -> {
                            rearmAndRestart()
                            return true
                        }
                        KeyEvent.KEYCODE_E -> {
                            exitAndClear()
                            return true
                        }
                    }
                }
                return super.dispatchKeyEvent(event)
            }

            if (isDebuggable &&
                lockdown.isDeviceOwner() &&
                event.keyCode == KeyEvent.KEYCODE_X &&
                event.repeatCount == 0
            ) {
                exitAndClear()
                return true
            }

            if (event.repeatCount == 0) {
                val apps = PhoneApps(this)
                when (event.keyCode) {
                    KeyEvent.KEYCODE_P -> { apps.open(apps.dialer); return true }
                    KeyEvent.KEYCODE_M -> { apps.open(apps.messages); return true }
                    KeyEvent.KEYCODE_C -> { apps.open(apps.camera); return true }
                }
            }

            statusText?.text = "$statusHeader\nkeyCode ${event.keyCode}\nscanCode ${event.scanCode}"
        }
        return super.dispatchKeyEvent(event)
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
}
