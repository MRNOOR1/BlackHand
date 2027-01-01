package com.blackhand.os

import android.app.Activity
import android.app.ActivityManager
import android.app.admin.DevicePolicyManager
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.IntentFilter

class LockdownManager(private val context: Context) {
    private val dpm = context.getSystemService(DevicePolicyManager::class.java)
    private val admin = BlackHandAdminReceiver.componentName(context)
    private val prefs = context
        .createDeviceProtectedStorageContext()
        .getSharedPreferences("bh_lockdown_state", Context.MODE_PRIVATE)

    var armed: Boolean
        get() = prefs.getBoolean(KEY_ARMED, true)
        set(value) {
            prefs.edit().putBoolean(KEY_ARMED, value).commit()
        }

    fun isDeviceOwner(): Boolean = dpm.isDeviceOwnerApp(context.packageName)

    fun isInLockTask(): Boolean {
        val am = context.getSystemService(ActivityManager::class.java)
        return am.lockTaskModeState == ActivityManager.LOCK_TASK_MODE_LOCKED
    }

    /** Call from Activity.onResume() once the window is in the foreground. */
    fun engage(activity: Activity) {
        if (!armed || !isDeviceOwner()) return

        val homeFilter = IntentFilter(Intent.ACTION_MAIN).apply {
            addCategory(Intent.CATEGORY_HOME)
            addCategory(Intent.CATEGORY_DEFAULT)
        }
        dpm.addPersistentPreferredActivity(
            admin,
            homeFilter,
            ComponentName(context, MainActivity::class.java)
        )

        val apps = PhoneApps(context)
        dpm.setLockTaskPackages(
            admin,
            setOfNotNull(
                context.packageName,
                "com.android.phone",
                "com.android.server.telecom",
                apps.dialer, // never remove: Android uses it for 000
                apps.messages,
                apps.camera,
            ).toTypedArray()
        )

        dpm.setLockTaskFeatures(
            admin,
            DevicePolicyManager.LOCK_TASK_FEATURE_GLOBAL_ACTIONS or
                DevicePolicyManager.LOCK_TASK_FEATURE_KEYGUARD or
                DevicePolicyManager.LOCK_TASK_FEATURE_HOME or
                DevicePolicyManager.LOCK_TASK_FEATURE_NOTIFICATIONS
        )

        if (!isInLockTask()) {
            activity.startLockTask()
        }
    }

    /** Clean reversible exit: disarms first so the next launch stays unlocked. */
    fun exitLockdown(activity: Activity, removeOwnership: Boolean = false) {
        armed = false
        if (isInLockTask()) {
            activity.stopLockTask()
        }
        if (!isDeviceOwner()) return

        dpm.setLockTaskPackages(admin, emptyArray())
        dpm.clearPackagePersistentPreferredActivities(admin, context.packageName)

        if (removeOwnership) {
            @Suppress("DEPRECATION")
            dpm.clearDeviceOwnerApp(context.packageName)
        }
    }

    companion object {
        private const val KEY_ARMED = "lockdown_armed"
    }
}
