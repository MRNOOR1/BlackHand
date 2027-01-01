package com.blackhand.os.ui

import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp
import com.blackhand.os.R

/**
 * The ONLY file in BlackHand that defines colours.
 * Authentic BlackHand TTY palette: strictly black, white, and terminal green.
 */
@Immutable
data class BhColors(
    val background: Color,
    val mainText: Color,
    val accent: Color,    // Terminal green highlight (selected bar, active accents)
    val hint: Color,      // Muted green for hints, timestamps, outgoing text, wordmark
    val line: Color,      // Dark green 1 dp TTY horizontal rules — never text
    val danger: Color,    // Stark white for alerts / destructive emphasis
)

private val DayColors = BhColors(
    background = Color(0xFF000000),
    mainText = Color(0xFFFFFFFF),
    accent = Color(0xFF22C55E),
    hint = Color(0xFF6BCB8B),
    line = Color(0xFF1F4D30),
    danger = Color(0xFFFFFFFF),
)

private val DarkColors = BhColors(
    background = Color(0xFF000000),
    mainText = Color(0xFFD8D8D8),
    accent = Color(0xFF1EA350),
    hint = Color(0xFF4B8F63),
    line = Color(0xFF143320),
    danger = Color(0xFFFFFFFF),
)

/**
 * Bundled monospace font (JetBrains Mono Regular & Bold, SIL OFL 1.1) in app/src/main/res/font/.
 */
val BhMonoFamily: FontFamily = FontFamily(
    Font(R.font.bh_mono_regular, FontWeight.Normal),
    Font(R.font.bh_mono_bold, FontWeight.Bold),
)

@Immutable
data class BhTypography(
    val status: TextStyle,
    val header: TextStyle,
    val rowLabel: TextStyle,
    val rowMeta: TextStyle,
    val body: TextStyle,
    val footer: TextStyle,
    val action: TextStyle,
)

private val BlackHandTtyTypography = BhTypography(
    status = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = 10.sp,
        letterSpacing = 0.4.sp,
        fontFeatureSettings = "tnum",
    ),
    header = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Bold,
        fontSize = 12.sp,
        letterSpacing = 0.8.sp,
    ),
    rowLabel = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = 12.sp,
        letterSpacing = 0.4.sp,
    ),
    rowMeta = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = 10.sp,
        letterSpacing = 0.3.sp,
        fontFeatureSettings = "tnum",
    ),
    body = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = 11.sp,
        lineHeight = 15.sp,
        letterSpacing = 0.2.sp,
    ),
    footer = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = 10.sp,
        letterSpacing = 0.6.sp,
    ),
    action = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = 11.sp,
        letterSpacing = 0.5.sp,
    ),
)

val LocalBhColors = staticCompositionLocalOf { DarkColors }
val LocalBhTypography = staticCompositionLocalOf { BlackHandTtyTypography }

object BhTheme {
    val colors: BhColors
        @Composable get() = LocalBhColors.current

    val typography: BhTypography
        @Composable get() = LocalBhTypography.current
}

@Composable
fun BlackHandTheme(
    darkMode: Boolean = true,
    content: @Composable () -> Unit,
) {
    CompositionLocalProvider(
        LocalBhColors provides if (darkMode) DarkColors else DayColors,
        LocalBhTypography provides BlackHandTtyTypography,
        content = content,
    )
}
