package com.blackhand.os.lockdown

import android.Manifest
import android.app.Activity
import android.app.ActivityManager
import android.app.admin.DevicePolicyManager
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import androidx.core.content.ContextCompat
import com.blackhand.os.BlackHandAdminReceiver
import com.blackhand.os.MainActivity
import com.blackhand.os.phone.PhoneApps

data class PermissionReport(
    val granted: Int,
    val total: Int,
    val missing: List<String>,
)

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

    fun permissionReport(): PermissionReport {
        val required = listOf(
            Manifest.permission.READ_PHONE_STATE to "PHONE_STATE",
            Manifest.permission.CALL_PHONE to "CALL",
            Manifest.permission.READ_CALL_LOG to "CALL_LOG",
            Manifest.permission.READ_CONTACTS to "CONTACTS",
            Manifest.permission.READ_SMS to "READ_SMS",
            Manifest.permission.SEND_SMS to "SEND_SMS",
        )
        val missing = required.mapNotNull { (perm, label) ->
            val ok = ContextCompat.checkSelfPermission(context, perm) == PackageManager.PERMISSION_GRANTED
            if (ok) null else label
        }
        return PermissionReport(
            granted = required.size - missing.size,
            total = required.size,
            missing = missing,
        )
    }

    /** Grant BlackHand's own runtime permissions silently as Device Owner (no pop-ups). */
    fun grantOwnPermissions() {
        if (!isDeviceOwner()) return
        val permissions = arrayOf(
            Manifest.permission.READ_PHONE_STATE,
            Manifest.permission.CALL_PHONE,
            Manifest.permission.READ_CALL_LOG,
            Manifest.permission.READ_CONTACTS,
            Manifest.permission.READ_SMS,
            Manifest.permission.SEND_SMS,
        )
        permissions.forEach { perm ->
            dpm.setPermissionGrantState(
                admin,
                context.packageName,
                perm,
                DevicePolicyManager.PERMISSION_GRANT_STATE_GRANTED,
            )
        }
    }

    /** Engage Device Owner Lock Task policy. Call from Activity.onResume(). */
    fun engage(activity: Activity) {
        if (!armed || !isDeviceOwner()) return

        grantOwnPermissions()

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

    /** Lock immediately to Android's hardware lock screen (HAND WHITE). */
    fun lockNow(): Boolean {
        if (!isDeviceOwner()) return false
        dpm.lockNow()
        return true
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
