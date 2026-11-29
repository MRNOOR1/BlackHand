#include "frame_renderer.h"
#include "draw_utils.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "config.h"
#include "bh_skin.h"
#include "platform/hardware.h"
#include "services/theme_service.h"


/* The panel's corners are rounded (about 28 px). On the first and last rows
 * the outer columns sit under the bezel, so the double-line border insets its
 * top and bottom runs and corner turns by BORDER_CORNER_INSET, and the sides
 * run only on the rows between; the corner cells carry background only. */
#define BORDER_CORNER_INSET 3   /* first safe column on the top/bottom rows */

static void draw_border(struct ncplane *phone, int rows, int cols) {
    ncplane_set_fg_rgb(phone, theme_border());
    ncplane_set_bg_rgb(phone, theme_bg());

    int x0  = BORDER_CORNER_INSET;
    int x1  = cols - 1 - BORDER_CORNER_INSET;   /* last safe column */
    int top = 0, bot = rows - 1;
    if (x1 <= x0) return;                        /* plane too narrow */

    /* top and bottom double rules, corner turns inside the safe span */
    ncplane_putstr_yx(phone, top, x0, "╔");
    ncplane_putstr_yx(phone, top, x1, "╗");
    ncplane_putstr_yx(phone, bot, x0, "╚");
    ncplane_putstr_yx(phone, bot, x1, "╝");
    for (int x = x0 + 1; x < x1; x++) {
        ncplane_putstr_yx(phone, top, x, "═");
        ncplane_putstr_yx(phone, bot, x, "═");
    }

    /* left and right double sides on the full-width rows only */
    for (int y = 1; y <= rows - 2; y++) {
        ncplane_putstr_yx(phone, y, 0,        "║");
        ncplane_putstr_yx(phone, y, cols - 1, "║");
    }
}

void draw_frame(struct ncplane *phone, int tick) {
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);

    ncplane_erase(phone);
    if (rows < (unsigned)FRAME_MIN_ROWS || cols < (unsigned)FRAME_MIN_COLS)
        return;

    /* ── Full-bleed background (covers every cell, including the four
     *    background-only corner cells — see the corner-safety note above) ── */
    ghost_fill_rect(phone, 0, 0, (int)rows, (int)cols, ' ', theme_bg(), theme_bg());

    /* ── Double-line themed perimeter border ─────────────────────────────── */
    draw_border(phone, (int)rows, (int)cols);

    /* ── Status strip on STATUS_ROW (row 1), never on the top
     *    corner-bleed row, and the divider under it. ───────────────────── */
    bh_status_strip(phone, tick);
    bh_divider(phone, 2);
}
