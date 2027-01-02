package com.blackhand.os.ui

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class KeyMapTest {

    @Test
    fun shellTypesCommandsAutocompletesAndExecutesOnEnter() {
        assertEquals(BhAction.TypeChar('p'), KeyMap.map(BhInputMode.Shell, BhKey.CharKey('p')))
        assertEquals(BhAction.Autocomplete, KeyMap.map(BhInputMode.Shell, BhKey.Tab))
        assertEquals(BhAction.DeleteChar, KeyMap.map(BhInputMode.Shell, BhKey.Backspace))
        assertEquals(BhAction.Activate, KeyMap.map(BhInputMode.Shell, BhKey.Enter))
        assertEquals(BhAction.MoveUp, KeyMap.map(BhInputMode.Shell, BhKey.Up))
    }

    @Test
    fun launcherMenuMovesWithWSAndQuickLaunchesDigits() {
        assertEquals(BhAction.MoveUp, KeyMap.map(BhInputMode.LauncherMenu, BhKey.CharKey('w')))
        assertEquals(BhAction.MoveDown, KeyMap.map(BhInputMode.LauncherMenu, BhKey.CharKey('s')))
        assertEquals(BhAction.QuickDigit(1), KeyMap.map(BhInputMode.LauncherMenu, BhKey.CharKey('1')))
        assertEquals(BhAction.QuickDigit(0), KeyMap.map(BhInputMode.LauncherMenu, BhKey.CharKey('0')))
        assertEquals(BhAction.Activate, KeyMap.map(BhInputMode.LauncherMenu, BhKey.Enter))
        assertNull(KeyMap.map(BhInputMode.LauncherMenu, BhKey.CharKey('a')))
    }

    @Test
    fun letterMovesInMenuAndTypesInTextBox() {
        assertEquals(BhAction.MoveUp, KeyMap.map(BhInputMode.Menu, BhKey.CharKey('w')))
        assertEquals(BhAction.MoveUp, KeyMap.map(BhInputMode.Menu, BhKey.CharKey('W')))
        assertEquals(BhAction.MoveDown, KeyMap.map(BhInputMode.Menu, BhKey.CharKey('s')))
        assertEquals(BhAction.NextTab, KeyMap.map(BhInputMode.Menu, BhKey.Tab))
        assertNull(KeyMap.map(BhInputMode.Menu, BhKey.CharKey('a')))

        assertEquals(BhAction.TypeChar('w'), KeyMap.map(BhInputMode.TextBox, BhKey.CharKey('w')))
        assertEquals(BhAction.TypeChar('s'), KeyMap.map(BhInputMode.TextBox, BhKey.CharKey('s')))
    }

    @Test
    fun dialerTypesPhoneDigitsSwitchesTabsAndMovesWithWS() {
        assertEquals(BhAction.TypeChar('+'), KeyMap.map(BhInputMode.Dialer, BhKey.CharKey('+')))
        assertEquals(BhAction.TypeChar('6'), KeyMap.map(BhInputMode.Dialer, BhKey.CharKey('6')))
        assertEquals(BhAction.NextTab, KeyMap.map(BhInputMode.Dialer, BhKey.Tab))
        assertEquals(BhAction.PrevTab, KeyMap.map(BhInputMode.Dialer, BhKey.Left))
        assertEquals(BhAction.MoveUp, KeyMap.map(BhInputMode.Dialer, BhKey.CharKey('w')))
        assertEquals(BhAction.MoveDown, KeyMap.map(BhInputMode.Dialer, BhKey.CharKey('s')))
        assertEquals(BhAction.DeleteChar, KeyMap.map(BhInputMode.Dialer, BhKey.Backspace))
        assertEquals(BhAction.Activate, KeyMap.map(BhInputMode.Dialer, BhKey.Enter))
    }

    @Test
    fun filterListTypesLettersAndOpensOnEnter() {
        assertEquals(BhAction.TypeChar('m'), KeyMap.map(BhInputMode.FilterList, BhKey.CharKey('m')))
        assertEquals(BhAction.NextTab, KeyMap.map(BhInputMode.FilterList, BhKey.Tab))
        assertEquals(BhAction.DeleteChar, KeyMap.map(BhInputMode.FilterList, BhKey.Backspace))
        assertEquals(BhAction.Activate, KeyMap.map(BhInputMode.FilterList, BhKey.Enter))
        assertEquals(BhAction.Back, KeyMap.map(BhInputMode.FilterList, BhKey.Back))
    }

    @Test
    fun textBoxSendsOnlyOnAltEnter() {
        assertEquals(BhAction.NewLine, KeyMap.map(BhInputMode.TextBox, BhKey.Enter))
        assertEquals(BhAction.Send, KeyMap.map(BhInputMode.TextBox, BhKey.AltEnter))
    }
}
