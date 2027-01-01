package com.blackhand.os

import android.app.admin.DeviceAdminReceiver
import android.content.ComponentName
import android.content.Context

class BlackHandAdminReceiver : DeviceAdminReceiver() {
    companion object {
        fun componentName(context: Context): ComponentName =
            ComponentName(context.applicationContext, BlackHandAdminReceiver::class.java)
    }
}
