package com.blackhand.os.phone

import android.content.Context
import android.content.Intent
import android.provider.MediaStore
import android.provider.Telephony
import android.telecom.TelecomManager
import android.widget.Toast

/** The phone's own apps that BlackHand opens. The allowlist uses the same names. */
class PhoneApps(private val context: Context) {
    val dialer: String?
        get() = context.getSystemService(TelecomManager::class.java).systemDialerPackage

    val messages: String?
        get() = Telephony.Sms.getDefaultSmsPackage(context)

    val camera: String?
        get() = Intent(MediaStore.INTENT_ACTION_STILL_IMAGE_CAMERA)
            .resolveActivity(context.packageManager)?.packageName

    fun open(packageName: String?) {
        val intent = packageName?.let { context.packageManager.getLaunchIntentForPackage(it) }
        if (intent == null) {
            Toast.makeText(context, "App not found", Toast.LENGTH_SHORT).show()
        } else {
            context.startActivity(intent)
        }
    }
}
