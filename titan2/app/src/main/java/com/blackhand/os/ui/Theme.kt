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
 * Strictly black, white, and P31 phosphor green (02 · BlackHand TTY).
 */
@Immutable
data class BhColors(
    val background: Color,
    val mainText: Color,
    val accent: Color,
    val hint: Color,
    val muted: Color,
    val line: Color,
    val bar: Color,
    val danger: Color,
)

enum class BhTextDensity {
    Compact,
    Comfort,
}

private val DayColors = BhColors(
    background = Color(0xFF050504),
    mainText = Color(0xFFFFFFFF),
    accent = Color(0xFF7AF298),
    hint = Color(0xFF47B365),
    muted = Color(0xFF2F7342),
    line = Color(0x427AF298),
    bar = Color(0x227AF298),
    danger = Color(0xFFFFFFFF),
)

private val DarkColors = BhColors(
    background = Color(0xFF000000),
    mainText = Color(0xFFE6EDF2),
    accent = Color(0xFF7AF298),
    hint = Color(0xFF3D9B56),
    muted = Color(0xFF2B663B),
    line = Color(0x387AF298),
    bar = Color(0x1C7AF298),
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
    val tmux: TextStyle,
    val header: TextStyle,
    val section: TextStyle,
    val log: TextStyle,
    val logCmd: TextStyle,
    val prompt: TextStyle,
    val chip: TextStyle,
    val rowTitle: TextStyle,
    val rowSub: TextStyle,
    val meta: TextStyle,
    val dialDisplay: TextStyle,
    val dialKey: TextStyle,
    val dialSub: TextStyle,
    val action: TextStyle,
    val keyHint: TextStyle,
)

private fun buildTypography(delta: Float): BhTypography = BhTypography(
    tmux = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = (8.8f + delta * 0.6f).sp,
        letterSpacing = 0.4.sp,
        fontFeatureSettings = "tnum",
    ),
    header = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Bold,
        fontSize = (10f + delta * 0.8f).sp,
        letterSpacing = 0.7.sp,
    ),
    section = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Bold,
        fontSize = (8.5f + delta * 0.6f).sp,
        letterSpacing = 0.9.sp,
    ),
    log = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = (10f + delta).sp,
        lineHeight = (14f + delta * 1.4f).sp,
    ),
    logCmd = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Bold,
        fontSize = (10f + delta).sp,
        lineHeight = (14f + delta * 1.4f).sp,
    ),
    prompt = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Bold,
        fontSize = (10.5f + delta).sp,
    ),
    chip = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = (8.8f + delta * 0.6f).sp,
        letterSpacing = 0.3.sp,
    ),
    rowTitle = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Bold,
        fontSize = (11f + delta).sp,
    ),
    rowSub = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = (9.2f + delta * 0.8f).sp,
        fontFeatureSettings = "tnum",
    ),
    meta = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = (8.5f + delta * 0.6f).sp,
        letterSpacing = 0.4.sp,
        fontFeatureSettings = "tnum",
    ),
    dialDisplay = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Bold,
        fontSize = (17.5f + delta).sp,
        letterSpacing = 1.2.sp,
        fontFeatureSettings = "tnum",
    ),
    dialKey = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Bold,
        fontSize = (12.5f + delta * 0.8f).sp,
        fontFeatureSettings = "tnum",
    ),
    dialSub = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = (7.2f + delta * 0.4f).sp,
        letterSpacing = 0.6.sp,
    ),
    action = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Bold,
        fontSize = (9.5f + delta * 0.7f).sp,
        letterSpacing = 0.6.sp,
    ),
    keyHint = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Normal,
        fontSize = (8f + delta * 0.5f).sp,
        letterSpacing = 0.4.sp,
    ),
)

private val CompactTypography = buildTypography(0f)
private val ComfortTypography = buildTypography(1.4f)

val LocalBhColors = staticCompositionLocalOf { DarkColors }
val LocalBhTypography = staticCompositionLocalOf { CompactTypography }

object BhTheme {
    val colors: BhColors
        @Composable get() = LocalBhColors.current

    val typography: BhTypography
        @Composable get() = LocalBhTypography.current
}

@Composable
fun BlackHandTheme(
    darkMode: Boolean = true,
    density: BhTextDensity = BhTextDensity.Compact,
    content: @Composable () -> Unit,
) {
    CompositionLocalProvider(
        LocalBhColors provides if (darkMode) DarkColors else DayColors,
        LocalBhTypography provides when (density) {
            BhTextDensity.Compact -> CompactTypography
            BhTextDensity.Comfort -> ComfortTypography
        },
        content = content,
    )
}
