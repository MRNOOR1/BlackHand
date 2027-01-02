package com.blackhand.os.ui

import android.view.KeyEvent

/**
 * The ONLY file that interprets keys. Screens consume [BhAction], never raw Android key codes.
 */
enum class BhInputMode {
    Shell,
    LauncherMenu,
    Menu,
    Dialer,
    FilterList,
    TextBox,
}

sealed interface BhKey {
    data object Up : BhKey
    data object Down : BhKey
    data object Left : BhKey
    data object Right : BhKey
    data object Tab : BhKey
    data object Enter : BhKey
    data object AltEnter : BhKey
    data object Back : BhKey
    data object Backspace : BhKey
    data class CharKey(val char: Char) : BhKey
}

sealed interface BhAction {
    data object MoveUp : BhAction
    data object MoveDown : BhAction
    data object PrevTab : BhAction
    data object NextTab : BhAction
    data object Autocomplete : BhAction
    data object Activate : BhAction
    data object Back : BhAction
    data object DeleteChar : BhAction
    data object Send : BhAction
    data object NewLine : BhAction
    data class QuickDigit(val digit: Int) : BhAction
    data class TypeChar(val char: Char) : BhAction
}

object KeyMap {
    fun map(mode: BhInputMode, key: BhKey): BhAction? = when (mode) {
        BhInputMode.Shell -> when (key) {
            BhKey.Up -> BhAction.MoveUp
            BhKey.Down -> BhAction.MoveDown
            BhKey.Tab -> BhAction.Autocomplete
            BhKey.Enter, BhKey.AltEnter -> BhAction.Activate
            BhKey.Back -> BhAction.Back
            BhKey.Backspace -> BhAction.DeleteChar
            is BhKey.CharKey -> BhAction.TypeChar(key.char)
            BhKey.Left, BhKey.Right -> null
        }

        BhInputMode.LauncherMenu -> when (key) {
            BhKey.Up -> BhAction.MoveUp
            BhKey.Down -> BhAction.MoveDown
            BhKey.Left -> BhAction.PrevTab
            BhKey.Right, BhKey.Tab -> BhAction.NextTab
            BhKey.Enter, BhKey.AltEnter -> BhAction.Activate
            BhKey.Back, BhKey.Backspace -> BhAction.Back
            is BhKey.CharKey -> when (val c = key.char.lowercaseChar()) {
                'w' -> BhAction.MoveUp
                's' -> BhAction.MoveDown
                in '0'..'9' -> BhAction.QuickDigit(c - '0')
                else -> null
            }
        }

        BhInputMode.Menu -> when (key) {
            BhKey.Up -> BhAction.MoveUp
            BhKey.Down -> BhAction.MoveDown
            BhKey.Left -> BhAction.PrevTab
            BhKey.Right, BhKey.Tab -> BhAction.NextTab
            BhKey.Enter, BhKey.AltEnter -> BhAction.Activate
            BhKey.Back, BhKey.Backspace -> BhAction.Back
            is BhKey.CharKey -> when (key.char.lowercaseChar()) {
                'w' -> BhAction.MoveUp
                's' -> BhAction.MoveDown
                else -> null
            }
        }

        BhInputMode.Dialer -> when (key) {
            BhKey.Up -> BhAction.MoveUp
            BhKey.Down -> BhAction.MoveDown
            BhKey.Left -> BhAction.PrevTab
            BhKey.Right, BhKey.Tab -> BhAction.NextTab
            BhKey.Enter, BhKey.AltEnter -> BhAction.Activate
            BhKey.Back -> BhAction.Back
            BhKey.Backspace -> BhAction.DeleteChar
            is BhKey.CharKey -> when {
                key.char in '0'..'9' || key.char == '+' || key.char == '*' || key.char == '#' ->
                    BhAction.TypeChar(key.char)
                key.char.lowercaseChar() == 'w' -> BhAction.MoveUp
                key.char.lowercaseChar() == 's' -> BhAction.MoveDown
                else -> null
            }
        }

        BhInputMode.FilterList -> when (key) {
            BhKey.Up -> BhAction.MoveUp
            BhKey.Down -> BhAction.MoveDown
            BhKey.Tab -> BhAction.NextTab
            BhKey.Enter, BhKey.AltEnter -> BhAction.Activate
            BhKey.Back -> BhAction.Back
            BhKey.Backspace -> BhAction.DeleteChar
            is BhKey.CharKey -> BhAction.TypeChar(key.char)
            BhKey.Left, BhKey.Right -> null
        }

        BhInputMode.TextBox -> when (key) {
            BhKey.Up -> BhAction.MoveUp
            BhKey.Down -> BhAction.MoveDown
            BhKey.AltEnter -> BhAction.Send
            BhKey.Enter -> BhAction.NewLine
            BhKey.Back -> BhAction.Back
            BhKey.Backspace -> BhAction.DeleteChar
            is BhKey.CharKey -> BhAction.TypeChar(key.char)
            BhKey.Left, BhKey.Right, BhKey.Tab -> null
        }
    }

    /** Translates an Android KeyEvent at the Activity boundary into a platform-neutral [BhKey]. */
    fun fromAndroidKeyEvent(event: KeyEvent): BhKey? {
        if (event.action != KeyEvent.ACTION_DOWN) return null
        return when (event.keyCode) {
            KeyEvent.KEYCODE_DPAD_UP -> BhKey.Up
            KeyEvent.KEYCODE_DPAD_DOWN -> BhKey.Down
            KeyEvent.KEYCODE_DPAD_LEFT -> BhKey.Left
            KeyEvent.KEYCODE_DPAD_RIGHT -> BhKey.Right
            KeyEvent.KEYCODE_TAB -> BhKey.Tab
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER -> {
                if (event.isAltPressed) BhKey.AltEnter else BhKey.Enter
            }
            KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_ESCAPE -> BhKey.Back
            KeyEvent.KEYCODE_DEL -> BhKey.Backspace
            else -> {
                val unicode = event.unicodeChar
                if (unicode != 0 && !Character.isISOControl(unicode)) {
                    BhKey.CharKey(unicode.toChar())
                } else {
                    null
                }
            }
        }
    }
}
