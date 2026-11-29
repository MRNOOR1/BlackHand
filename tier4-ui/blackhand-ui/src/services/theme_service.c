#include "theme_service.h"
#include "settings_service.h"
#include "../config.h"

/* Amber Ledger: amber phosphor on near-black. Night mode dims it (below). */
static const bh_theme_t k_theme =
    { "amber-ledger", "Amber Ledger",
      0x0B0B09, 0xFAC775, 0xBA7517, 0x854F0B, 0x633806,
      0xFAC775, 0x0B0B09, 0xFAC775, 0xBA7517,
      SEL_CURSOR, ST_GLYPH, DV_SOLID, FT_WORDMARK, 0,0,0,0 };

static int        g_dark_mode = 0;
static bh_theme_t g_dark_theme;

/* Darken a single RGB color by 55%. 0 is a sentinel (meaning "inherit"),
 * so it is passed through unchanged. */
static uint32_t dark(uint32_t c) {
    if (c == 0) return 0;
    uint8_t r = (uint8_t)(((c >> 16) & 0xFF) * 55 / 100);
    uint8_t g = (uint8_t)(((c >>  8) & 0xFF) * 55 / 100);
    uint8_t b = (uint8_t)( (c        & 0xFF) * 55 / 100);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

static void build_dark_theme(void) {
    const bh_theme_t *s = &k_theme;
    g_dark_theme          = *s;            /* copy id, label, style enums, flags */
    g_dark_theme.bg       = dark(s->bg);
    g_dark_theme.bright   = dark(s->bright);
    g_dark_theme.mid      = dark(s->mid);
    g_dark_theme.dim      = dark(s->dim);
    g_dark_theme.deep     = dark(s->deep);
    g_dark_theme.sel_bg   = dark(s->sel_bg);
    g_dark_theme.sel_fg   = dark(s->sel_fg);
    g_dark_theme.accent   = dark(s->accent);
    g_dark_theme.accent2  = dark(s->accent2);
}

void theme_service_init(void) {
    theme_service_sync_from_settings();
}

void theme_service_sync_from_settings(void) {
    g_dark_mode = settings_service_get_bool(SETTINGS_KEY_NIGHT_MODE) ? 1 : 0;
    if (g_dark_mode) build_dark_theme();
}

const bh_theme_t *theme_active(void) {
    if (g_dark_mode) return &g_dark_theme;
    return &k_theme;
}

uint32_t theme_bg(void)           { return theme_active()->bg; }
uint32_t theme_text_primary(void) { return theme_active()->bright; }
uint32_t theme_text_muted(void)   { return theme_active()->mid; }
uint32_t theme_border(void)       { return theme_active()->deep; }
uint32_t theme_dim(void)          { return theme_active()->dim; }
uint32_t theme_deep(void)         { return theme_active()->deep; }

uint32_t theme_accent(void) {
    const bh_theme_t *t = theme_active();
    return t->accent ? t->accent : t->bright;
}

uint32_t theme_selection_bg(void) {
    const bh_theme_t *t = theme_active();
    return t->sel_bg ? t->sel_bg : t->bright;
}

uint32_t theme_selection_text(void) {
    const bh_theme_t *t = theme_active();
    return t->sel_fg ? t->sel_fg : t->bg;
}

const char *theme_rule_glyph(void) {
    /* Single-cell glyph used by screens that draw their own content rules. */
    switch (theme_active()->div_style) {
        case DV_DOT: return ".";
        case DV_DBL: return "=";
        default:     return "─"; /* light horizontal */
    }
}

int theme_service_is_dark(void) {
    return theme_active()->is_light ? 0 : 1;
}

/* ---- global semantic action colors (darken on the light theme) ----------- */
uint32_t theme_affirm_border(void)   { return theme_active()->is_light ? 0x2F8A3D : 0x97C459; }
uint32_t theme_affirm_text(void)     { return theme_active()->is_light ? 0x1F6B2E : 0xC0DD97; }
uint32_t theme_destruct_border(void) { return 0xA32D2D; }
uint32_t theme_destruct_text(void)   { return theme_active()->is_light ? 0x8E2424 : 0xF09595; }

