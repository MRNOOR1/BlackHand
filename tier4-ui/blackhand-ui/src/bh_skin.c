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

/* 3-cell battery bracket "[##.]" using full/low thirds. */
static void battery_bracket(char *buf, size_t n, int pct) {
    int thirds = (pct + 16) / 33;        /* 0..3 */
    if (thirds > 3) thirds = 3;
    if (thirds < 0) thirds = 0;
    char inner[16] = "";
    for (int i = 0; i < 3; i++) strcat(inner, i < thirds ? "▓" : "░"); /* ▓ / ░ */
    snprintf(buf, n, "[%s]", inner);
}

/* signal ramp glyph by bars (0..4). */
static const char *signal_ramp(int bars, int connected) {
    if (!connected) return "▁▁▁";          /* ▁▁▁ */
    switch (bars) {
        case 0: return "▁▁▁";              /* ▁▁▁ */
        case 1: return "▂▁▁";              /* ▂▁▁ */
        case 2: return "▂▄▁";              /* ▂▄▁ */
        case 3: return "▂▄▆";              /* ▂▄▆ */
        default:return "▂▄▆";              /* ▂▄▆ */
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  STATUS STRIP
 * ════════════════════════════════════════════════════════════════════════ */
void bh_status_strip(struct ncplane *n, int tick) {
    (void)tick;
    unsigned urows, ucols;
    ncplane_dim_yx(n, &urows, &ucols);
    int cols = (int)ucols;
    if (cols < 12) return;

    const bh_theme_t *t = theme_active();
    battery_status_t  b = hardware_get_battery();
    cellular_status_t c = hardware_get_cellular();

    char clk[12]; clock_hm(clk, sizeof(clk));
    int center = (cols - (int)strlen(clk)) / 2;
    int left   = 2;
    int row    = STATUS_ROW;

    put2(n, row, left, t->mid, t->bg, signal_ramp(c.signal_bars, c.connected));
    put2(n, row, center, t->bright, t->bg, clk);
    char bat[16]; battery_bracket(bat, sizeof(bat), b.percent);
    put2(n, row, cols - 2 - (int)strlen(bat), t->mid, t->bg, bat);
}

/* ══════════════════════════════════════════════════════════════════════════
 *  DIVIDER
 * ════════════════════════════════════════════════════════════════════════ */
void bh_divider(struct ncplane *n, int row) {
    unsigned urows, ucols;
    ncplane_dim_yx(n, &urows, &ucols);
    const bh_theme_t *t = theme_active();
    ncplane_set_fg_rgb(n, t->deep);
    ncplane_set_bg_rgb(n, t->bg);
    for (int x = 2; x < (int)ucols - 2; x++) ncplane_putstr_yx(n, row, x, "─");
}

/* ══════════════════════════════════════════════════════════════════════════
 *  FOOTER
 * ════════════════════════════════════════════════════════════════════════ */
void bh_footer(struct ncplane *n) {
    unsigned urows, ucols;
    ncplane_dim_yx(n, &urows, &ucols);
    int rows = (int)urows, cols = (int)ucols;
    if (rows < 4 || cols < 8) return;
    const bh_theme_t *t = theme_active();

    ncplane_set_fg_rgb(n, t->deep);
    ncplane_set_bg_rgb(n, t->bg);
    for (int x = 2; x < cols - 2; x++) ncplane_putstr_yx(n, rows - 3, x, "─");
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
    int rlen = (int)strlen(right);
    char buf[64];
    uint32_t sbg = sel ? theme_selection_bg() : t->bg;
    uint32_t fg  = sel ? theme_selection_text() : t->mid;

    if (sel) ghost_fill_rect(n, row, col - 1, 1, width + 2, ' ', fg, sbg);
    snprintf(buf, sizeof(buf), "%s %s", sel ? ">" : " ", left);
    put2(n, row, col, fg, sbg, buf);
    if (rlen) put2(n, row, col + width - rlen, sel ? fg : t->dim, sbg, right);
}

/* ══════════════════════════════════════════════════════════════════════════
 *  ACTION CELLS  (global semantic colors)
 * ════════════════════════════════════════════════════════════════════════ */
void bh_action_cells(struct ncplane *n, const char *left, const char *right, int focus) {
    unsigned urows, ucols;
    ncplane_dim_yx(n, &urows, &ucols);
    int rows = (int)urows, cols = (int)ucols;
    if (rows < 4 || cols < 12) return;
    const bh_theme_t *t = theme_active();
    if (!left)  left  = "OK";
    if (!right) right = "NO";

    int frow  = rows - 2;
    int mid   = cols / 2;
    int lw    = mid - 3;             /* left cell inner width  */
    int gap   = 3;
    int lx    = 2;
    int rx    = mid + 1;
    int rw    = cols - 2 - rx;
    (void)gap; (void)lw; (void)rw;

    uint32_t ab = theme_affirm_border(),  at = theme_affirm_text();
    uint32_t db = theme_destruct_border(), dt = theme_destruct_text();

    /* left = affirmative */
    {
        int focused = (focus == 0);
        int cw = mid - 1 - lx;
        if (focused) ghost_fill_rect(n, frow, lx, 1, cw, ' ', t->bg, ab);
        int tx = lx + (cw - (int)strlen(left)) / 2;
        put2(n, frow, tx, focused ? t->bg : at, focused ? ab : t->bg, left);
        /* side ticks to read as a bordered cell */
        put2(n, frow, lx, focused ? t->bg : ab, focused ? ab : t->bg, "[");
        put2(n, frow, lx + cw - 1, focused ? t->bg : ab, focused ? ab : t->bg, "]");
    }
    /* right = destructive */
    {
        int focused = (focus == 1);
        int cw = cols - 2 - rx;
        if (focused) ghost_fill_rect(n, frow, rx, 1, cw, ' ', t->bg, db);
        int tx = rx + (cw - (int)strlen(right)) / 2;
        put2(n, frow, tx, focused ? t->bg : dt, focused ? db : t->bg, right);
        put2(n, frow, rx, focused ? t->bg : db, focused ? db : t->bg, "[");
        put2(n, frow, rx + cw - 1, focused ? t->bg : db, focused ? db : t->bg, "]");
    }
}
