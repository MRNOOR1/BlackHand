# BlackHand OS — Unihertz Titan 2 Elite Porting Roadmap & Instructions

**Target device:** Unihertz Titan 2 Elite (4.03" 1080x1200 AMOLED 401 PPI, physical `TitanKey` QWERTY, Android 16 / API 36)  
**Architecture:** Stock Android 16 untouched underneath (no bootloader unlock, no root) + single locked-down BlackHand app provisioned as **Device Owner + Lock Task Mode**, acting as **Default Home + Default Dialer + Default SMS**, powered by your reused **BlackHand C core via Android NDK (JNI)**.  
**Discipline:** Same `CLAUDE.md` rules as CM4 — one tier at a time, smallest clean code that works, host + emulator checks green first, and only you apply `titan2-tierN-pass` tags after hardware proof.

---

## Architecture Map (CM4 -> Titan 2 Elite)

| CM4 BlackHand | Titan 2 Elite Equivalent |
|---|---|
| `tier0-build` + `tier1-boot` (Buildroot, PID 1, `svc-mgr`) | Stock Android 16 + **Device Owner / Lock Task Mode** |
| `tier2-display` + `tier4-ui` (`notcurses` 30x17, `bh_skin.c`) | Single fullscreen **Kotlin Activity** (Amber Ledger UI + `dispatchKeyEvent` QWERTY) |
| `tier3-plumbing` (`cJSON`, `country_codes`, `storage`, `pin`) | **Reused C core** compiled with **NDK r28+** into `libblackhand_core.so` (called via JNI) |
| `tier5-phone` (`SIM7600` AT commands + ALSA) | Android **`InCallService` / `TelecomManager`** (VoLTE + audio) & **`SmsManager` / `SmsReceiver`** |

---

## Prerequisites & Toolchain Setup (Before Tier 0)

1. **Install Android Studio** (latest stable supporting **AGP 8.9.0+** and **Android 16 / API 36**).
2. In **Android Studio > Settings > Languages & Frameworks > Android SDK**:
   - **SDK Platforms:** Install **Android 16 (API 36)** (and an **AOSP / Android Open Source** system image without Play Store, or ensure zero Google accounts are signed in, so `dpm set-device-owner` succeeds).
   - **SDK Tools:** Install **NDK (Side by side) r28+** (required for automatic 16 KB ELF page alignment on Android 15/16), **CMake**, **Android SDK Platform-Tools (`adb`)**, and **Android Emulator**.
3. **Create your Virtual Titan 2 Elite (AVD):**
   - Open **Device Manager > Create Virtual Device > New Hardware Profile**:
     - Name: `Titan 2 Elite (Virtual)`
     - Screen size: `4.03"`
     - Resolution: `1080 x 1200` px
     - Input: Check **Has Hardware Keyboard** (`hw.keyboard = yes`)
   - Pick the **Android 16 (API 36)** system image and finish.
4. **Verify `adb` and simulated phone events from your terminal:**
   ```bash
   adb devices
   adb emu gsm call +61412345678          # simulate an incoming call
   adb emu gsm cancel +61412345678        # hang up remote side
   adb emu sms send +61412345678 "Hello"  # simulate an incoming SMS
   ```
5. **Create a clean branch in your repo** (leaves CM4 `main` completely untouched):
   ```bash
   git checkout -b titan2/phase-1
   ```

---

## Tier 0 — Project Skeleton, Zero-Network Guardrails & Key Loop
**Goal:** A tiny Android 16 + Native C++ project in `titan2/` that builds cleanly, proves JNI works, enforces zero internet/backups, and catches physical keyboard presses on a blank Amber Ledger canvas.

### Steps
1. Create an Android project under `titan2/` using the **Native C++** template (Kotlin + CMake) with:
   - `compileSdk = 36`, `targetSdk = 36`, `minSdk = 34` (API 34 is the minimum for `setDefaultDialerApplication`; use `36` if Titan 2 Elite-only).
   - AGP `8.9.0+` and NDK `r28+`.
2. **Lock down zero-network & backup rules in `AndroidManifest.xml` immediately:**
   ```xml
   <uses-permission android:name="android.permission.INTERNET" tools:node="remove" />
   <uses-permission android:name="android.permission.ACCESS_NETWORK_STATE" tools:node="remove" />
   ```
   Set `android:allowBackup="false"` on `<application>` and add `android:dataExtractionRules` + `android:fullBackupContent` excluding all paths (blocks both cloud backup and device-to-device transfer).
3. **Render a bare fullscreen edge-to-edge screen:**
   - Remember Android 16 enforces edge-to-edge (no opt-out); handle system window insets cleanly and hide system bars via `WindowInsetsControllerCompat`.
   - Paint `#050504` background + `#FAC775` text showing a JNI `ping` -> `pong` check and the last physical `KeyEvent` keycode + scan code.
4. **Suppress the soft keyboard** so your physical keyboard always drives the UI directly (intercept keys in `dispatchKeyEvent`).

### Pass Gate (T0)
- `./gradlew clean testDebugUnitTest assembleDebug` passes with zero errors.
- `unzip -l app/build/outputs/apk/debug/app-debug.apk | grep libblackhand_core.so` confirms `arm64-v8a` `.so` is packaged and 16 KB aligned.
- App launches on the virtual Titan 2 Elite, displays `pong` from C, and logs hardware keypresses without any soft keyboard appearing.

---

## Tier 1 — Device Owner & Lock Task Mode (Single-OS Lockdown)
**Goal:** Turn BlackHand into the sole OS on screen while guaranteeing you can NEVER permanently lock yourself out.

### Steps
1. **Create `BlackHandAdminReceiver : DeviceAdminReceiver()`** in `AndroidManifest.xml`:
   - `android:permission="android.permission.BIND_DEVICE_ADMIN"`
   - `android:exported="true"`
   - Intent filter: `android.app.action.DEVICE_ADMIN_ENABLED`
   - Meta-data `res/xml/device_admin.xml`: **OMIT `<wipe-data />`** so BlackHand can never trigger an accidental full-device factory reset.
2. **Register `MainActivity` as a Home Launcher:**
   - Add `<category android:name="android.intent.category.HOME" />` and `<category android:name="android.intent.category.DEFAULT" />` alongside `ACTION_MAIN` + `CATEGORY_LAUNCHER`.
3. **Safety guardrails (NON-NEGOTIABLE — implement BEFORE calling `startLockTask()`):**
   - Keep `android:testOnly="true"` in `debug` builds so `adb shell dpm remove-active-admin <pkg>/.BlackHandAdminReceiver` always works.
   - **Never** apply `DISALLOW_DEBUGGING_FEATURES`, `DISALLOW_USB_FILE_TRANSFER`, or `DISALLOW_SAFE_BOOT`.
   - Add a **3-crash circuit breaker** stored in Device Encrypted (DE) prefs: if startup crashes 3 times inside 60 seconds, skip `startLockTask()` and show a minimal recovery screen.
4. **Wire `DevicePolicyManager` startup policy:**
   - Pin BlackHand as default Home via `addPersistentPreferredActivity(...)`.
   - Call `setLockTaskPackages(admin, arrayOf(packageName, /* plus stock dialer/telecom/emergency packages */))`.
   - Call `setLockTaskFeatures(admin, DevicePolicyManager.LOCK_TASK_FEATURE_GLOBAL_ACTIONS)` — hides Status Bar, Home, Recents, Notifications, and Keyguard while keeping the Power menu.
   - Enter lockdown with `startLockTask()`.
5. **Wire clean reversible exit (for later PIN-gated Settings):**
   - Unhide any hidden packages (`setApplicationHidden(..., false)`), clear `setLockTaskPackages`, call `clearPackagePersistentPreferredActivities`, call `stopLockTask()`, and (only if explicitly removing ownership) call `clearDeviceOwnerApp(packageName)`.

### Provision & Test on Emulator (T1)
```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell dpm set-device-owner <pkg>/.BlackHandAdminReceiver
adb shell dumpsys device_policy | grep -A3 "Device Owner"
adb shell dumpsys activity activities | grep mLockTaskModeState
```
- **Pass:** Home, Recents, and notification shade are blocked; `adb reboot` boots straight back into BlackHand in Lock Task Mode; your debug escape (`dpm remove-active-admin` or exit button) cleanly exits Lock Task.

---

## Tier 2 — Port Your Real BlackHand C Core (NDK + JNI)
**Goal:** Reuse `tier3-plumbing` (`cJSON.c`, `country_codes.c`, storage logic) and `pin_service.c` directly inside `libblackhand_core.so`, fixing the five security/Android traps upfront.

### Steps
1. **Link your C files in `CMakeLists.txt`** (no Unix sockets needed — call storage functions directly in-process via a thin `jni_bridge.c` wrapper).
2. **Apply these 5 required hardening fixes while wiring JNI:**
   - **Fix `000` emergency rewrite bug in `country_codes.c`:** `country_codes.c` currently rewrites leading `"00"` to `"+"`, turning Australia's `000` into `+0` (and prefixing `112`/`911` with `+61`). Check `TelephonyManager.isEmergencyNumber()` + a static set (`000`, `112`, `911`, `999`) **before** calling `phone_normalize()`, and never normalize emergency numbers.
   - **Widen fixed path buffers in `storage_service.c`:** Android's `filesDir` (`/data/user/0/<pkg>/files`) is much longer than `/data`. Replace `path[160]`/`tmp[256]`/`dir[256]` with `PATH_MAX` and check every `snprintf` return value (`n < 0 || (size_t)n >= sizeof(buf)`). Remove process-wide `umask(077)` and open temp files with `open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600)` + `fdopen()`. Replace global `sync()` in `storage_wipe()` with `fsync()` on the data directories.
   - **Use safe UTF-8 `jbyteArray` + mutex over JNI:** Never use `GetStringUTFChars()` (Java Modified UTF-8 corrupts 4-byte emojis and NUL bytes). Pass Kotlin `String.toByteArray(Charsets.UTF_8)` (stripping `\u0000`) as `jbyteArray` + length. Guard all C storage/PIN calls with one `pthread_mutex_t`. Map alphanumeric SMS senders (e.g., `"MYBANK"`) to `alpha_<sha256_16>` directories instead of raw strings.
   - **Persist PIN lockout across reboots:** Save `fail_count`, `boot_count` (`Settings.Global.BOOT_COUNT`), and `lockout_until_elapsed_ms` atomically to `security.json` on each wrong PIN so killing the app or rebooting cannot reset brute-force throttling. Replace silent `"0000"` auto-provisioning with an explicit first-run PIN setup screen. Zero PIN buffers immediately (`Arrays.fill` in Kotlin, `OPENSSL_cleanse` / `explicit_bzero` in C).
   - **Keep `WHITE WIPE` honest and app-scoped:** Never call `DevicePolicyManager.wipeData()`. Wipe C storage + BlackHand-owned SMS/call/contact records + notifications + prefs; only report success and reset PIN/defaults if **every** store succeeds (else show `WIPE INCOMPLETE`).

### Pass Gate (T2)
- All C unit tests pass on host (including `000`/`112`/`911` emergency passthrough, E.164 `0412 345 678` -> `+61412345678`, corrupt JSON never overwritten, `bhpin2` verify + persisted lockout, and atomic `WHITE WIPE`).
- On emulator: save a contact and toggle a setting, run `adb shell am force-stop <pkg>` and `adb reboot`, confirm both survive and `adb shell run-as <pkg> ls -laR files/` shows `0700`/`0600` permissions only.

---

## Tier 3 — Amber Ledger UI, Physical QWERTY & `HAND WHITE` Lock
**Goal:** Build your chosen BlackHand UI concept (Home, Contacts, Settings, `HAND WHITE` lock/PIN) for the 1080x1200 AMOLED and physical keyboard.

### Design & Ergonomics Rules to Bake In
- **Contrast:** Reserve `#854F0B` for dividers/static branding only; use `#BA7517` or brighter (`#FAC775`) for all key hints, timestamps, and counters.
- **AMOLED Night Mode:** Use true `#000000` black with calibrated `#C99A4E` primary and `#9E6E2B` secondary tokens (never uniform 55% CSS/alpha dimming).
- **Status strip:** Numeric battery (`78%` / `78%+`, turning `#F09595` below 20%) instead of blurry 3-block stipples.
- **`HAND WHITE` security:**
  - Set `WindowManager.LayoutParams.FLAG_SECURE` on `HAND WHITE` and PIN screens (blocks Recents thumbnails/screenshots).
  - Keep Android's hardware Keyguard/FBE enabled (never call `setKeyguardDisabled(true)`).
  - Single root navigation gate in `MainActivity`: while `HAND WHITE` is active, every `onResume`/`onNewIntent`/post-call return goes straight back to `HAND WHITE`.
  - Include an unmistakable, PIN-free **`[000] EMERGENCY CALL`** button/direct-dial path right on `HAND WHITE` that launches `TelecomManager.createLaunchEmergencyDialerIntent(null)`.
- **Danger separation:** Put `EXIT TO ANDROID` and `WHITE WIPE` under a separated `DANGER` divider in `#F09595` requiring PIN + two-step confirm.
- **Keyboard grammar:** Standardize one physical key grammar across every screen (e.g., physical `BACK`/`DEL` instead of `ESC`, consistent list nav + digit shortcuts, >=48dp touch targets for touch fallback).

### Pass Gate (T3)
- Every screen renders cleanly at 1080x1200 in Day and Night AMOLED with zero clipped text and zero soft keyboard popups.
- `HAND WHITE` auto-locks after `timeout_sec`, enforces persisted PIN lockout, blocks Settings/Home bypasses, and opens Emergency Dialer without PIN.

---

## Tier 4 — Default Dialer (`InCallService`), Default SMS & `000` Emergency
**Goal:** Own real voice calls and SMS end-to-end inside BlackHand's UI.

### Steps
1. **Default Dialer (`ROLE_DIALER`) manifest & service:**
   - Export `BlackHandInCallService : InCallService()` with `android:permission="android.permission.BIND_INCALL_SERVICE"`, `<action android:name="android.telecom.InCallService"/>`, and `<meta-data android:name="android.telecom.IN_CALL_SERVICE_UI" android:value="true"/>`. Never return a null binder or disable the component at runtime.
   - Declare an `ACTION_DIAL` activity handler.
   - Set programmatically as Device Owner: `dpm.setDefaultDialerApplication(packageName)`.
   - Place calls via `TelecomManager.placeCall(uri, extras)` (never `ACTION_CALL`).
   - Handle `Call.Callback` states (`DIALING`, `RINGING`, `ACTIVE`, `DISCONNECTED`), audible ringtone on incoming calls, `setMuted()`, `setAudioRoute()` (earpiece / speaker / Bluetooth), DTMF tones, and write call history to your C storage core on disconnect.
   - Set `setShowWhenLocked(true)` and `setTurnScreenOn(true)` on the call UI, and **never** put default Enter focus on `[D] END CALL` (prevents accidental hang-ups).
2. **Default SMS (`ROLE_SMS`) manifest & components:**
   - Declare all 4 required exported components:
     1. `SmsReceiver` (`android:permission="android.permission.BROADCAST_SMS"`, action `android.provider.Telephony.SMS_DELIVER`)
     2. `MmsReceiver` (`android:permission="android.permission.BROADCAST_WAP_PUSH"`, action `android.provider.Telephony.WAP_PUSH_DELIVER`, mimeType `application/vnd.wap.mms-message`)
     3. Compose Activity (`ACTION_SENDTO` for `sms`, `smsto`, `mms`, `mmsto`)
     4. `HeadlessSmsSendService` (`android:permission="android.permission.SEND_RESPOND_VIA_MESSAGE"`, action `android.intent.action.RESPOND_VIA_MESSAGE`)
   - Set programmatically as Device Owner: `dpm.setDefaultSmsApplication(admin, packageName)`.
   - Reassemble multipart SMS PDUs, normalize sender through C core, store atomically, and send via `SmsManager` (3-line auto-growing compose box, `ALT+ENTER` to send so accidental thumb Enter doesn't fire half-written texts).

### Emulator Test Gate (T4)
```bash
adb shell cmd role get-role-holders android.app.role.DIALER
adb shell cmd role get-role-holders android.app.role.SMS
adb emu gsm call +61412345678
adb emu sms send +61412345678 "Coffee on Lygon St at 4?"
```
- **Pass:** Both roles return `<pkg>`, incoming/outgoing simulated calls transition cleanly and log to C storage under `+61412345678`, incoming/outgoing SMS persist across reboot, and `000` hands off to the system emergency dialer even while locked in Lock Task Mode.

---

## Tier 5 — Real Titan 2 Elite Bring-Up & Optional Tool Allowlist
**Goal:** Move from emulator to the physical Unihertz Titan 2 Elite without breaking VoLTE, `000`, or the hardware keyboard.

### Steps (When the Phone Arrives)
1. **Before locking anything down — verify Australian carrier VoLTE + `000` compatibility:**
   - Insert your Telstra/Optus/Vodafone SIM on stock Android 16, verify VoLTE calling works and confirm your carrier doesn't block the IMEI under ACMA's post-3G rules.
2. **Discover exact Unihertz stock telecom/emergency packages via `adb`:**
   ```bash
   adb shell cmd role get-role-holders android.app.role.DIALER
   adb shell cmd role get-role-holders android.app.role.EMERGENCY
   ```
   Add those exact packages (plus `com.android.phone` and `com.android.server.telecom`) to `setLockTaskPackages`, and **never** hide them with `setApplicationHidden`.
3. **Provision Device Owner on a clean profile:**
   - Factory reset (or remove every account in `Settings > Accounts`), enable Developer Options + USB Debugging, install your APK, and run `adb shell dpm set-device-owner <pkg>/.BlackHandAdminReceiver`.
4. **Tune `TitanKey` physical QWERTY mappings:**
   - Inspect live key events on the phone (`Sym` = `KEYCODE_SYM` scan code `253`, `Fn` = scan code `251`, capacitive keyboard scroll events) — remember `adb shell input keyevent` uses `Virtual.kcm`, not `TitanKey.kcm`, so always verify key bindings with your own thumbs on hardware.
5. **Add optional `TOOLS` allowlist (Camera2 / Maps):**
   - Put only exact chosen package names in `setLockTaskPackages` (never transitive Chrome/Play Store escapes).
   - Verify `HAND WHITE` auto-lock pulls focus back from Maps/Camera2 and releases the camera cleanly (`adb shell dumpsys media.camera` shows zero leaked clients).
6. **Hardware proof & git tags:**
   - Run real two-way VoLTE calls, multipart SMS, reboot persistence, `WHITE WIPE`, and `000` emergency dialer launch check (without dialing live `000` accidentally), then apply `titan2-tierN-pass` tags!

---

## Daily Study Rhythm (While Waiting for Shipping)

- **Week 1:** Prerequisites + **Tier 0** + **Tier 1** (Emulator running + Device Owner Lock Task proven on virtual Titan 2 Elite).
- **Week 2–3:** **Tier 2** (NDK + JNI compiling your real BlackHand C files + host tests green).
- **Week 3–4:** **Tier 3** (Your finalized UI concept + QWERTY input + `HAND WHITE`).
- **Week 4–5:** **Tier 4** (`InCallService` + SMS tested with `adb emu gsm` / `adb emu sms`).
- **Phone Arrival Weekend:** **Tier 5** (Carrier check, real `TitanKey` tuning, Device Owner provisioning, `titan2-tierN-pass`).
