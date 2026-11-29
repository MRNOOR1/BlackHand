#ifndef THEME_SERVICE_H
#define THEME_SERVICE_H
/*
 * theme_service.h
 * ----------------------------------------------------------------------------
 * BlackHand OS theme engine. Implements the 12-theme token model from the
 * UI Design Pack (v1.1). Apps own layout; themes own color, selection style,
 * status-strip format, divider style and footer. Every screen reads ONLY from
 * the active theme through the accessors below -- no screen draws raw colors.
 *
 *   1  amber-ledger     5  rushnyk          9  blueprint
 *   2  phosphor-index   6  thermal-index   10  dossier (light)
 *   3  redline-mono     7  instrument      11  one-bit
 *   4  vale-signal      8  boot-rite       12  polar-night
 * ----------------------------------------------------------------------------
 */
#include <stdint.h>

typedef struct {
    const char    *id;         /* "amber-ledger"        */
    const char    *label;      /* "Amber Ledger" (menu) */
    uint32_t       bg;         /* background            */
    uint32_t       bright;     /* selected / active     */
    uint32_t       mid;        /* unselected items      */
    uint32_t       dim;        /* hints, secondary      */
    uint32_t       deep;       /* dividers, faint marks */
    uint32_t       sel_bg;     /* inverted-bar bg (0 = use bright) */
    uint32_t       sel_fg;     /* text on sel_bg  (0 = use bg)     */
    uint32_t       accent;     /* identity accent (red/aurora; 0 = none) */
    uint32_t       accent2;    /* secondary accent              */
} bh_theme_t;

/* lifecycle ----------------------------------------------------------------- */
void theme_service_init(void);
void theme_service_sync_from_settings(void);

/* the active theme ---------------------------------------------------------- */
const bh_theme_t *theme_active(void);

/* token accessors (legacy names preserved for existing screens) ------------- */
uint32_t theme_bg(void);
uint32_t theme_text_primary(void);   /* -> bright */
uint32_t theme_text_muted(void);     /* -> mid    */
uint32_t theme_border(void);         /* -> deep   */
uint32_t theme_dim(void);            /* -> dim    */
uint32_t theme_deep(void);           /* -> deep   */
uint32_t theme_accent(void);         /* identity accent (falls back to bright) */
uint32_t theme_selection_bg(void);
uint32_t theme_selection_text(void);
const char *theme_rule_glyph(void);

/* global semantic action colors (NOT theme tokens) ------------------------ */
uint32_t theme_affirm_border(void);
uint32_t theme_affirm_text(void);
uint32_t theme_destruct_border(void);
uint32_t theme_destruct_text(void);


#endif
