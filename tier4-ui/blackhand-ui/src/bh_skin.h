#ifndef BH_SKIN_H
#define BH_SKIN_H
/* The pieces every screen draws with: status strip, divider, footer, list
 * rows and the two action cells, all in the theme's colours. */
#include <notcurses/notcurses.h>

/* Signal, clock and battery on STATUS_ROW. */
void bh_status_strip(struct ncplane *n, int tick);

/* The rule under the status strip. */
void bh_divider(struct ncplane *n, int row);

/* The rule and wordmark at the bottom. */
void bh_footer(struct ncplane *n);

/* One list row: the label, a right-aligned value (may be NULL or ""), and a
 * cursor bar when sel is non-zero. */
void bh_list_item(struct ncplane *n, int row, int col, int width,
                  const char *left, const char *right, int sel);

/* Two global semantic action cells (left = affirmative, right = destructive).
 * focus: 0 = left focused, 1 = right focused, -1 = neither. */
void bh_action_cells(struct ncplane *n, const char *left, const char *right, int focus);

#endif
