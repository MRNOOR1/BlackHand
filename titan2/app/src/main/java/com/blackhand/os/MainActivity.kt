package com.blackhand.os

import android.graphics.Color
import android.graphics.Typeface
import android.os.Bundle
import android.view.Gravity
import android.view.KeyEvent
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat

class MainActivity : AppCompatActivity() {

    private lateinit var text: TextView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        text = TextView(this).apply {
            setBackgroundColor(Color.parseColor("#050504"))
            setTextColor(Color.parseColor("#FAC775"))
            typeface = Typeface.MONOSPACE
            textSize = 20f
            gravity = Gravity.CENTER
            text = ping()
        }
        setContentView(text)

        WindowInsetsControllerCompat(window, window.decorView).apply {
            hide(WindowInsetsCompat.Type.systemBars())
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (event.action == KeyEvent.ACTION_DOWN) {
            text.text = "${ping()}\nkeyCode ${event.keyCode}\nscanCode ${event.scanCode}"
        }
        return super.dispatchKeyEvent(event)
    }

    external fun ping(): String

    companion object {
        init {
            System.loadLibrary("blackhand_core")
        }
    }
}
