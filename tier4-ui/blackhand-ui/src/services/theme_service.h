#ifndef THEME_SERVICE_H
#define THEME_SERVICE_H
/* The UI's colours: one theme, Amber Ledger, dimmed when night mode is on.
 * Screens take every colour from the accessors below, never raw values. */
#include <stdint.h>

typedef struct {
    uint32_t bg;         /* background            */
    uint32_t bright;     /* selected / active     */
    uint32_t mid;        /* unselected items      */
    uint32_t dim;        /* hints, secondary      */
    uint32_t deep;       /* dividers, faint marks */
    uint32_t sel_bg;     /* inverted-bar bg       */
    uint32_t sel_fg;     /* text on sel_bg        */
} bh_theme_t;

/* lifecycle ----------------------------------------------------------------- */
void theme_service_init(void);
void theme_service_sync_from_settings(void);

/* the active theme ---------------------------------------------------------- */
const bh_theme_t *theme_active(void);

/* colour accessors ---------------------------------------------------------- */
uint32_t theme_bg(void);
uint32_t theme_text_primary(void);   /* -> bright */
uint32_t theme_text_muted(void);     /* -> mid    */
uint32_t theme_border(void);         /* -> deep   */
uint32_t theme_selection_bg(void);
uint32_t theme_selection_text(void);
const char *theme_rule_glyph(void);

/* global semantic action colors (NOT theme tokens) ------------------------ */
uint32_t theme_affirm_border(void);
uint32_t theme_affirm_text(void);
uint32_t theme_destruct_border(void);
uint32_t theme_destruct_text(void);

#endif
