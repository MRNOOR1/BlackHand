package com.blackhand.os.ui

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class KeyMapTest {

    @Test
    fun letterMovesInMenuAndTypesInTextBox() {
        assertEquals(BhAction.MoveUp, KeyMap.map(BhInputMode.Menu, BhKey.CharKey('w')))
        assertEquals(BhAction.MoveUp, KeyMap.map(BhInputMode.Menu, BhKey.CharKey('W')))
        assertEquals(BhAction.MoveDown, KeyMap.map(BhInputMode.Menu, BhKey.CharKey('s')))
        assertNull(KeyMap.map(BhInputMode.Menu, BhKey.CharKey('a')))

        assertEquals(BhAction.TypeChar('w'), KeyMap.map(BhInputMode.TextBox, BhKey.CharKey('w')))
        assertEquals(BhAction.TypeChar('s'), KeyMap.map(BhInputMode.TextBox, BhKey.CharKey('s')))
    }

    @Test
    fun dialerTypesPhoneDigitsAndMovesWithWS() {
        assertEquals(BhAction.TypeChar('+'), KeyMap.map(BhInputMode.Dialer, BhKey.CharKey('+')))
        assertEquals(BhAction.TypeChar('6'), KeyMap.map(BhInputMode.Dialer, BhKey.CharKey('6')))
        assertEquals(BhAction.MoveUp, KeyMap.map(BhInputMode.Dialer, BhKey.CharKey('w')))
        assertEquals(BhAction.MoveDown, KeyMap.map(BhInputMode.Dialer, BhKey.CharKey('s')))
        assertEquals(BhAction.DeleteChar, KeyMap.map(BhInputMode.Dialer, BhKey.Backspace))
        assertEquals(BhAction.Activate, KeyMap.map(BhInputMode.Dialer, BhKey.Enter))
    }

    @Test
    fun filterListTypesLettersAndOpensOnEnter() {
        assertEquals(BhAction.TypeChar('m'), KeyMap.map(BhInputMode.FilterList, BhKey.CharKey('m')))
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
