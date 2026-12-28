#include "theme_service.h"
#include "settings_service.h"
#include "../config.h"

/* Amber Ledger: amber phosphor on near-black. Night mode dims it (below). */
static const bh_theme_t k_theme = {
    0x0B0B09, 0xFAC775, 0xBA7517, 0x854F0B, 0x633806, 0xFAC775, 0x0B0B09
};

static int        g_dark_mode = 0;
static bh_theme_t g_dark_theme;

/* Darken a single RGB color by 55%. */
static uint32_t dark(uint32_t c) {
    uint8_t r = (uint8_t)(((c >> 16) & 0xFF) * 55 / 100);
    uint8_t g = (uint8_t)(((c >>  8) & 0xFF) * 55 / 100);
    uint8_t b = (uint8_t)( (c        & 0xFF) * 55 / 100);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

void theme_service_init(void) {
    g_dark_theme.bg     = dark(k_theme.bg);
    g_dark_theme.bright = dark(k_theme.bright);
    g_dark_theme.mid    = dark(k_theme.mid);
    g_dark_theme.dim    = dark(k_theme.dim);
    g_dark_theme.deep   = dark(k_theme.deep);
    g_dark_theme.sel_bg = dark(k_theme.sel_bg);
    g_dark_theme.sel_fg = dark(k_theme.sel_fg);
    theme_service_sync_from_settings();
}

void theme_service_sync_from_settings(void) {
    g_dark_mode = settings_service_get_bool(SETTINGS_KEY_NIGHT_MODE) ? 1 : 0;
}

const bh_theme_t *theme_active(void) {
    return g_dark_mode ? &g_dark_theme : &k_theme;
}

uint32_t theme_bg(void)             { return theme_active()->bg; }
uint32_t theme_text_primary(void)   { return theme_active()->bright; }
uint32_t theme_text_muted(void)     { return theme_active()->mid; }
uint32_t theme_border(void)         { return theme_active()->deep; }
uint32_t theme_selection_bg(void)   { return theme_active()->sel_bg; }
uint32_t theme_selection_text(void) { return theme_active()->sel_fg; }

/* Single-cell glyph used by screens that draw their own content rules. */
const char *theme_rule_glyph(void) { return "─"; }

/* ---- global semantic action colors --------------------------------------- */
uint32_t theme_affirm_border(void)   { return 0x97C459; }
uint32_t theme_affirm_text(void)     { return 0xC0DD97; }
uint32_t theme_destruct_border(void) { return 0xA32D2D; }
uint32_t theme_destruct_text(void)   { return 0xF09595; }
