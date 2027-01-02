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
 * Supports the 4 V3 Studio themes:
 *  01 · BlackHand Classic (CM4 double-line Amber Ledger)
 *  02 · BlackHand TTY (Interactive terminal shell with P31 Green / VT220 Amber / Ice)
 *  03 · Silent Monolith (Pure OLED architectural void)
 *  04 · Atelier 66 Minimal (Braun / Leica pocket instrument)
 */
enum class BhDesignTheme(
    val id: String,
    val code: String,
    val displayName: String,
    val shortName: String,
    val tagline: String,
) {
    Classic("classic", "01", "BlackHand Classic", "CLASSIC", "CM4 double-line Amber Ledger"),
    Tty("tty", "02", "BlackHand TTY", "TTY", "Interactive terminal shell"),
    Monolith("monolith", "03", "Silent Monolith", "MONOLITH", "Pure OLED architectural void"),
    Atelier("atelier", "04", "Atelier 66 Minimal", "ATELIER 66", "Braun / Leica pocket instrument"),
    ;

    fun next(): BhDesignTheme {
        val all = entries
        return all[(ordinal + 1) % all.size]
    }

    companion object {
        fun fromId(id: String?): BhDesignTheme = entries.firstOrNull { it.id == id } ?: Tty
    }
}

enum class BhTtyPhosphor(
    val id: String,
    val label: String,
) {
    Green("green", "P31 GREEN"),
    Amber("amber", "VT220 AMBER"),
    Ice("ice", "ICE WHITE"),
    ;

    fun next(): BhTtyPhosphor {
        val all = entries
        return all[(ordinal + 1) % all.size]
    }

    companion object {
        fun fromId(id: String?): BhTtyPhosphor = entries.firstOrNull { it.id == id } ?: Green
    }
}

enum class BhTextDensity {
    Compact,
    Comfort,
}

@Immutable
data class BhColors(
    val background: Color,
    val surface: Color,
    val mainText: Color,
    val accent: Color,
    val hint: Color,
    val muted: Color,
    val line: Color,
    val bar: Color,
    val selectedBg: Color,
    val selectedText: Color,
    val selectedSub: Color,
    val affirm: Color,
    val affirmBorder: Color,
    val danger: Color,
    val dangerBorder: Color,
    val badgeBg: Color,
    val badgeText: Color,
    val switchTrack: Color,
    val switchKnobOff: Color,
)

// ── 01 · BLACKHAND CLASSIC (CM4 Amber Ledger) ──
private val ClassicDayColors = BhColors(
    background = Color(0xFF0B0B09),
    surface = Color(0xFF14120D),
    mainText = Color(0xFFFAC775),
    accent = Color(0xFFFAC775),
    hint = Color(0xFFBA7517),
    muted = Color(0xFF854F0B),
    line = Color(0xFF633806),
    bar = Color(0x1FFAC775),
    selectedBg = Color(0xFFFAC775),
    selectedText = Color(0xFF0B0B09),
    selectedSub = Color(0xCC0B0B09),
    affirm = Color(0xFFC0DD97),
    affirmBorder = Color(0xFF97C459),
    danger = Color(0xFFF09595),
    dangerBorder = Color(0xFFA32D2D),
    badgeBg = Color(0xFFFAC775),
    badgeText = Color(0xFF0B0B09),
    switchTrack = Color(0xFF16120B),
    switchKnobOff = Color(0xFF854F0B),
)

private val ClassicNightColors = BhColors(
    background = Color(0xFF000000),
    surface = Color(0xFF0C0A06),
    mainText = Color(0xFFC99A4E),
    accent = Color(0xFFC99A4E),
    hint = Color(0xFF9E6E2B),
    muted = Color(0xFF6E4A1B),
    line = Color(0xFF4A300F),
    bar = Color(0x1CC99A4E),
    selectedBg = Color(0xFFC99A4E),
    selectedText = Color(0xFF000000),
    selectedSub = Color(0xCC000000),
    affirm = Color(0xFF9CB876),
    affirmBorder = Color(0xFF6E8F41),
    danger = Color(0xFFD67A7A),
    dangerBorder = Color(0xFF822424),
    badgeBg = Color(0xFFC99A4E),
    badgeText = Color(0xFF000000),
    switchTrack = Color(0xFF0E0B06),
    switchKnobOff = Color(0xFF6E4A1B),
)

// ── 02 · BLACKHAND TTY (P31 Green / VT220 Amber / Ice White) ──
private fun ttyColors(phosphor: BhTtyPhosphor, darkMode: Boolean): BhColors {
    val bg = if (darkMode) Color(0xFF000000) else Color(0xFF050504)
    val mainText = if (darkMode) Color(0xFFE6EDF2) else Color(0xFFFFFFFF)
    return when (phosphor) {
        BhTtyPhosphor.Green -> BhColors(
            background = bg,
            surface = Color(0xFF080E09),
            mainText = mainText,
            accent = Color(0xFF7AF298),
            hint = if (darkMode) Color(0xFF3D9B56) else Color(0xFF47B365),
            muted = if (darkMode) Color(0xFF2B663B) else Color(0xFF2F7342),
            line = if (darkMode) Color(0x387AF298) else Color(0x427AF298),
            bar = if (darkMode) Color(0x1C7AF298) else Color(0x227AF298),
            selectedBg = if (darkMode) Color(0x1C7AF298) else Color(0x227AF298),
            selectedText = mainText,
            selectedSub = Color(0xFF7AF298),
            affirm = Color(0xFF7AF298),
            affirmBorder = Color(0xFF7AF298),
            danger = Color(0xFFFFFFFF),
            dangerBorder = Color(0xFFFFFFFF),
            badgeBg = Color(0xFF7AF298),
            badgeText = Color(0xFF000000),
            switchTrack = Color(0xFF080E09),
            switchKnobOff = Color(0xFF2B663B),
        )
        BhTtyPhosphor.Amber -> BhColors(
            background = bg,
            surface = Color(0xFF100C06),
            mainText = mainText,
            accent = Color(0xFFFAC775),
            hint = Color(0xFF9E6E2B),
            muted = Color(0xFF6E5329),
            line = Color(0x3BFAC775),
            bar = Color(0x1FFAC775),
            selectedBg = Color(0x1FFAC775),
            selectedText = mainText,
            selectedSub = Color(0xFFFAC775),
            affirm = Color(0xFFFAC775),
            affirmBorder = Color(0xFFFAC775),
            danger = Color(0xFFF09595),
            dangerBorder = Color(0xFFF09595),
            badgeBg = Color(0xFFFAC775),
            badgeText = Color(0xFF000000),
            switchTrack = Color(0xFF100C06),
            switchKnobOff = Color(0xFF6E5329),
        )
        BhTtyPhosphor.Ice -> BhColors(
            background = bg,
            surface = Color(0xFF0C0F12),
            mainText = Color(0xFFFFFFFF),
            accent = Color(0xFFE6EDF2),
            hint = Color(0xFF8D9AA6),
            muted = Color(0xFF58636E),
            line = Color(0x38E6EDF2),
            bar = Color(0x1CE6EDF2),
            selectedBg = Color(0x1CE6EDF2),
            selectedText = Color(0xFFFFFFFF),
            selectedSub = Color(0xFFE6EDF2),
            affirm = Color(0xFFE6EDF2),
            affirmBorder = Color(0xFFE6EDF2),
            danger = Color(0xFFF09595),
            dangerBorder = Color(0xFFF09595),
            badgeBg = Color(0xFFE6EDF2),
            badgeText = Color(0xFF000000),
            switchTrack = Color(0xFF0C0F12),
            switchKnobOff = Color(0xFF58636E),
        )
    }
}

// ── 03 · SILENT MONOLITH (Pure OLED Void) ──
private val MonolithDayColors = BhColors(
    background = Color(0xFF000000),
    surface = Color(0xFF0A0908),
    mainText = Color(0xFFF5EFE4),
    accent = Color(0xFFF3BA63),
    hint = Color(0xFFBA8236),
    muted = Color(0xFF6E675C),
    line = Color(0x2EF3BA63),
    bar = Color(0x14F3BA63),
    selectedBg = Color(0x14F3BA63),
    selectedText = Color(0xFFF5EFE4),
    selectedSub = Color(0xFFF3BA63),
    affirm = Color(0xFFF5EFE4),
    affirmBorder = Color(0xFFF3BA63),
    danger = Color(0xFFF09595),
    dangerBorder = Color(0xFFA32D2D),
    badgeBg = Color(0xFFF3BA63),
    badgeText = Color(0xFF000000),
    switchTrack = Color(0xFF100E0C),
    switchKnobOff = Color(0xFF6E675C),
)

private val MonolithNightColors = BhColors(
    background = Color(0xFF000000),
    surface = Color(0xFF070605),
    mainText = Color(0xFFCBB082),
    accent = Color(0xFFC48C3D),
    hint = Color(0xFF855B22),
    muted = Color(0xFF524535),
    line = Color(0x29C48C3D),
    bar = Color(0x12C48C3D),
    selectedBg = Color(0x12C48C3D),
    selectedText = Color(0xFFCBB082),
    selectedSub = Color(0xFFC48C3D),
    affirm = Color(0xFFCBB082),
    affirmBorder = Color(0xFFC48C3D),
    danger = Color(0xFFD67A7A),
    dangerBorder = Color(0xFF822424),
    badgeBg = Color(0xFFC48C3D),
    badgeText = Color(0xFF000000),
    switchTrack = Color(0xFF0B0907),
    switchKnobOff = Color(0xFF524535),
)

// ── 04 · ATELIER 66 MINIMAL (Braun / Leica Instrument) ──
private val AtelierDayColors = BhColors(
    background = Color(0xFF151412),
    surface = Color(0xFF0D0C0B),
    mainText = Color(0xFFECE6D9),
    accent = Color(0xFFEB5E28),
    hint = Color(0xFF8B857A),
    muted = Color(0xFF6B665D),
    line = Color(0x22ECE6D9),
    bar = Color(0x0DECE6D9),
    selectedBg = Color(0xFFEDE7DA),
    selectedText = Color(0xFF161513),
    selectedSub = Color(0xFF4F4A42),
    affirm = Color(0xFFEDE7DA),
    affirmBorder = Color(0xFFEB5E28),
    danger = Color(0xFFF6B0AB),
    dangerBorder = Color(0xFFEB5E28),
    badgeBg = Color(0xFFEB5E28),
    badgeText = Color(0xFFFFFFFF),
    switchTrack = Color(0xFF0C0B0A),
    switchKnobOff = Color(0xFF6B665D),
)

private val AtelierNightColors = BhColors(
    background = Color(0xFF000000),
    surface = Color(0xFF090908),
    mainText = Color(0xFFD4C8B2),
    accent = Color(0xFFC95224),
    hint = Color(0xFF7D7568),
    muted = Color(0xFF595349),
    line = Color(0x26ECE6D9),
    bar = Color(0x14ECE6D9),
    selectedBg = Color(0xFF23201B),
    selectedText = Color(0xFFE5D8C0),
    selectedSub = Color(0xFFC95224),
    affirm = Color(0xFFE5D8C0),
    affirmBorder = Color(0xFFC95224),
    danger = Color(0xFFE38E88),
    dangerBorder = Color(0xFFC95224),
    badgeBg = Color(0xFFC95224),
    badgeText = Color(0xFFFFFFFF),
    switchTrack = Color(0xFF090908),
    switchKnobOff = Color(0xFF595349),
)

private val DotClassic = Color(0xFFFAC775)
private val DotTty = Color(0xFF7AF298)
private val DotMonolith = Color(0xFFF5EFE4)
private val DotAtelier = Color(0xFFEB5E28)

private val DotPhosGreen = Color(0xFF7AF298)
private val DotPhosAmber = Color(0xFFFAC775)
private val DotPhosIce = Color(0xFFE6EDF2)

/**
 * Bundled monospace font (JetBrains Mono Regular & Bold, SIL OFL 1.1) in app/src/main/res/font/.
 */
val BhMonoFamily: FontFamily = FontFamily(
    Font(R.font.bh_mono_regular, FontWeight.Normal),
    Font(R.font.bh_mono_bold, FontWeight.Bold),
)

val BhSansFamily: FontFamily = FontFamily.SansSerif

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
    // Theme-specific Home typography
    val classicClock: TextStyle,
    val classicMenu: TextStyle,
    val monolithHour: TextStyle,
    val monolithSep: TextStyle,
    val monolithMinute: TextStyle,
    val monolithMenu: TextStyle,
    val monolithMenuSel: TextStyle,
    val atelierTime: TextStyle,
    val atelierTab: TextStyle,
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
    classicClock = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Bold,
        fontSize = (13f + delta * 0.8f).sp,
        letterSpacing = 0.8.sp,
        fontFeatureSettings = "tnum",
    ),
    classicMenu = TextStyle(
        fontFamily = BhMonoFamily,
        fontWeight = FontWeight.Bold,
        fontSize = (14.5f + delta).sp,
        letterSpacing = 1.4.sp,
    ),
    monolithHour = TextStyle(
        fontFamily = BhSansFamily,
        fontWeight = FontWeight.ExtraLight,
        fontSize = (66f + delta * 3f).sp,
        letterSpacing = (-2.5).sp,
        fontFeatureSettings = "tnum",
    ),
    monolithSep = TextStyle(
        fontFamily = BhSansFamily,
        fontWeight = FontWeight.ExtraLight,
        fontSize = (48f + delta * 2f).sp,
        fontFeatureSettings = "tnum",
    ),
    monolithMinute = TextStyle(
        fontFamily = BhSansFamily,
        fontWeight = FontWeight.SemiBold,
        fontSize = (66f + delta * 3f).sp,
        letterSpacing = (-2.5).sp,
        fontFeatureSettings = "tnum",
    ),
    monolithMenu = TextStyle(
        fontFamily = BhSansFamily,
        fontWeight = FontWeight.Normal,
        fontSize = (15f + delta).sp,
        letterSpacing = 0.4.sp,
    ),
    monolithMenuSel = TextStyle(
        fontFamily = BhSansFamily,
        fontWeight = FontWeight.SemiBold,
        fontSize = (15f + delta).sp,
        letterSpacing = 0.4.sp,
    ),
    atelierTime = TextStyle(
        fontFamily = BhSansFamily,
        fontWeight = FontWeight.Bold,
        fontSize = (48f + delta * 2.5f).sp,
        letterSpacing = (-1.6).sp,
        fontFeatureSettings = "tnum",
    ),
    atelierTab = TextStyle(
        fontFamily = BhSansFamily,
        fontWeight = FontWeight.SemiBold,
        fontSize = (13f + delta * 0.9f).sp,
        letterSpacing = 0.5.sp,
    ),
)

private val CompactTypography = buildTypography(0f)
private val ComfortTypography = buildTypography(1.4f)

val LocalBhDesignTheme = staticCompositionLocalOf { BhDesignTheme.Tty }
val LocalBhColors = staticCompositionLocalOf { ttyColors(BhTtyPhosphor.Green, true) }
val LocalBhTypography = staticCompositionLocalOf { CompactTypography }

object BhTheme {
    val design: BhDesignTheme
        @Composable get() = LocalBhDesignTheme.current

    val colors: BhColors
        @Composable get() = LocalBhColors.current

    val typography: BhTypography
        @Composable get() = LocalBhTypography.current

    fun previewDot(theme: BhDesignTheme): Color = when (theme) {
        BhDesignTheme.Classic -> DotClassic
        BhDesignTheme.Tty -> DotTty
        BhDesignTheme.Monolith -> DotMonolith
        BhDesignTheme.Atelier -> DotAtelier
    }

    fun phosphorDot(phosphor: BhTtyPhosphor): Color = when (phosphor) {
        BhTtyPhosphor.Green -> DotPhosGreen
        BhTtyPhosphor.Amber -> DotPhosAmber
        BhTtyPhosphor.Ice -> DotPhosIce
    }
}

@Composable
fun BlackHandTheme(
    design: BhDesignTheme = BhDesignTheme.Tty,
    ttyPhosphor: BhTtyPhosphor = BhTtyPhosphor.Green,
    darkMode: Boolean = true,
    density: BhTextDensity = BhTextDensity.Compact,
    content: @Composable () -> Unit,
) {
    val colors = when (design) {
        BhDesignTheme.Classic -> if (darkMode) ClassicNightColors else ClassicDayColors
        BhDesignTheme.Tty -> ttyColors(ttyPhosphor, darkMode)
        BhDesignTheme.Monolith -> if (darkMode) MonolithNightColors else MonolithDayColors
        BhDesignTheme.Atelier -> if (darkMode) AtelierNightColors else AtelierDayColors
    }
    CompositionLocalProvider(
        LocalBhDesignTheme provides design,
        LocalBhColors provides colors,
        LocalBhTypography provides when (density) {
            BhTextDensity.Compact -> CompactTypography
            BhTextDensity.Comfort -> ComfortTypography
        },
        content = content,
    )
}
