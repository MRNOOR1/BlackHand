#include "bh_skin.h"
#include "config.h"
#include "draw_utils.h"
#include "platform/hardware.h"
#include "services/theme_service.h"

#include <string.h>
#include <stdio.h>
#include <time.h>

/* ── small local helpers ──────────────────────────────────────────────────── */

/* Draw text with an explicit fg AND bg (the highlight path: ghost_set forces
 * bg back to the theme background, which would erase a selection bar). */
static void put2(struct ncplane *n, int row, int col,
                 uint32_t fg, uint32_t bg, const char *s) {
    ncplane_set_fg_rgb(n, fg);
    ncplane_set_bg_rgb(n, bg);
    ncplane_putstr_yx(n, row, col, s);
}

static void clock_hm(char *buf, size_t n) {
    time_t t = time(NULL);
    struct tm tm;
    if (localtime_r(&t, &tm)) snprintf(buf, n, "%02d:%02d", tm.tm_hour, tm.tm_min);
    else                      snprintf(buf, n, "00:00");
}

/* 3-cell battery bracket " [##.]" using full/low thirds, "+[##.]" on the cable
 * (display width 6). */
static void battery_bracket(char *buf, size_t n, int pct, bool charging) {
    if (pct < 0) { snprintf(buf, n, " [ ? ]"); return; }
    int thirds = (pct + 16) / 33;        /* 0..3 */
    if (thirds > 3) thirds = 3;
    if (thirds < 0) thirds = 0;
    char inner[16] = "";
    for (int i = 0; i < 3; i++) strcat(inner, i < thirds ? "▓" : "░");
    snprintf(buf, n, "%c[%s]", charging ? '+' : ' ', inner);
}

/* signal ramp glyph by bars (0..4). */
static const char *signal_ramp(int bars, int connected) {
    if (!connected) return "▁▁▁";
    switch (bars) {
        case 0: return "▁▁▁";
        case 1: return "▂▁▁";
        case 2: return "▂▄▁";
        default: return "▂▄▆";
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  STATUS STRIP
 * ════════════════════════════════════════════════════════════════════════ */
void bh_status_strip(struct ncplane *n) {
    unsigned urows, ucols;
    ncplane_dim_yx(n, &urows, &ucols);
    int cols = (int)ucols;
    if (cols < 12) return;

    const bh_theme_t *t = theme_active();
    battery_status_t  b = hardware_get_battery();
    cellular_status_t c = hardware_get_cellular();

    char clk[12]; clock_hm(clk, sizeof(clk));
    int center = (cols - (int)strlen(clk)) / 2;
    int row    = STATUS_ROW;

    put2(n, row, 2, t->mid, t->bg, signal_ramp(c.signal_bars, c.connected));
    put2(n, row, center, t->bright, t->bg, clk);
    char bat[16]; battery_bracket(bat, sizeof(bat), b.percent, b.charging);
    put2(n, row, cols - 2 - 6, b.percent >= 0 && b.percent <= BATTERY_LOW ? theme_destruct_text() : t->mid,
         t->bg, bat);
    if (b.warn) {
        char low[24];
        snprintf(low, sizeof(low), "BATTERY LOW %d%%", b.percent);
        ghost_text(n, row + 1, CONTENT_COL, theme_destruct_text(), low);
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  DIVIDER & HEADER & FOOTER
 * ════════════════════════════════════════════════════════════════════════ */
void bh_divider(struct ncplane *n, int row) {
    unsigned urows, ucols;
    ncplane_dim_yx(n, &urows, &ucols);
    const bh_theme_t *t = theme_active();
    ncplane_set_fg_rgb(n, t->deep);
    ncplane_set_bg_rgb(n, t->bg);
    for (int x = 2; x < (int)ucols - 2; x++) ncplane_putstr_yx(n, row, x, "─");
}

void bh_header(struct ncplane *n, const char *title) {
    unsigned urows, ucols;
    ncplane_dim_yx(n, &urows, &ucols);
    int width = INNER_WIDTH(ucols);
    (void)urows;

    ncplane_set_fg_rgb(n, theme_text_primary());
    ncplane_set_bg_rgb(n, theme_bg());
    ncplane_putstr_yx(n, CONTENT_START_ROW, CONTENT_COL, title ? title : "");

    const char *rule = theme_rule_glyph();
    if (width > 0)
        ghost_hline(n, CONTENT_START_ROW + 1, CONTENT_COL, width,
                    (rule && rule[0]) ? rule : "-", theme_text_muted());
}

void bh_footer(struct ncplane *n) {
    unsigned urows, ucols;
    ncplane_dim_yx(n, &urows, &ucols);
    int rows = (int)urows, cols = (int)ucols;
    if (rows < 4 || cols < 8) return;
    const bh_theme_t *t = theme_active();

    bh_divider(n, rows - 3);
    put2(n, rows - 2, 2, t->dim, t->bg, "BLACKHAND");
}

/* ══════════════════════════════════════════════════════════════════════════
 *  LIST ITEM
 * ════════════════════════════════════════════════════════════════════════ */
void bh_list_item(struct ncplane *n, int row, int col, int width,
                  const char *left, const char *right, int sel) {
    const bh_theme_t *t = theme_active();
    if (!left)  left  = "";
    if (!right) right = "";
    char right_clean[64];
    bh_sanitize(right_clean, sizeof(right_clean), right);
    int rw = bh_display_width(right_clean);
    int max_left = width - 2 - (rw > 0 ? rw + 1 : 0);
    if (max_left < 0) max_left = 0;

    char fit_left[256], buf[264];
    bh_utf8_fit(fit_left, sizeof(fit_left), left, max_left);

    uint32_t sbg = sel ? theme_selection_bg() : t->bg;
    uint32_t fg  = sel ? theme_selection_text() : t->mid;

    if (sel) ghost_fill_rect(n, row, col - 1, 1, width + 2, ' ', fg, sbg);
    snprintf(buf, sizeof(buf), "%s %s", sel ? ">" : " ", fit_left);
    put2(n, row, col, fg, sbg, buf);
    if (rw > 0 && rw <= width) put2(n, row, col + width - rw, sel ? fg : t->dim, sbg, right_clean);
}

/* ══════════════════════════════════════════════════════════════════════════
 *  ACTION CELLS  (global semantic colors)
 * ════════════════════════════════════════════════════════════════════════ */
static void draw_action_cell(struct ncplane *n, int frow, int x, int cw,
                             const char *label, int focused,
                             uint32_t border_col, uint32_t text_col, uint32_t bg) {
    if (cw < 2) return;
    if (focused) ghost_fill_rect(n, frow, x, 1, cw, ' ', bg, border_col);
    int tx = x + (cw - bh_display_width(label)) / 2;
    if (tx < x + 1) tx = x + 1;
    put2(n, frow, tx, focused ? bg : text_col, focused ? border_col : bg, label);
    put2(n, frow, x, focused ? bg : border_col, focused ? border_col : bg, "[");
    put2(n, frow, x + cw - 1, focused ? bg : border_col, focused ? border_col : bg, "]");
}

void bh_action_cells(struct ncplane *n, const char *left, const char *right, int focus) {
    unsigned urows, ucols;
    ncplane_dim_yx(n, &urows, &ucols);
    int rows = (int)urows, cols = (int)ucols;
    if (rows < 4 || cols < 12) return;
    const bh_theme_t *t = theme_active();
    if (!left)  left  = "OK";
    if (!right) right = "NO";

    int frow = rows - 2;
    int mid  = cols / 2;
    int lx   = 2;
    int rx   = mid + 1;

    draw_action_cell(n, frow, lx, mid - 1 - lx, left, focus == 0,
                     theme_affirm_border(), theme_affirm_text(), t->bg);
    draw_action_cell(n, frow, rx, cols - 2 - rx, right, focus == 1,
                     theme_destruct_border(), theme_destruct_text(), t->bg);
}
