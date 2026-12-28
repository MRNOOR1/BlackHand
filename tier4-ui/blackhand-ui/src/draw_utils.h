#ifndef DRAW_UTILS_H
#define DRAW_UTILS_H

#include <stddef.h>
#include <stdint.h>
#include <notcurses/notcurses.h>

void ghost_set(struct ncplane *n, uint32_t fg);
void ghost_text(struct ncplane *n, int row, int col, uint32_t colour, const char *text);
void ghost_hline(struct ncplane *n, int row, int col, int length, const char *glyph, uint32_t colour);
void ghost_fill_rect(struct ncplane *n, int row, int col, int h, int w, char ch, uint32_t fg, uint32_t bg);
void ghost_label_value(struct ncplane *n, int row, int label_col, int value_col, const char *label, const char *value);
void ghost_softkeys(struct ncplane *n, const char *left_label, const char *right_label);
void ghost_popup_box(struct ncplane *n, int w, int h, int *out_top, int *out_left);
void ghost_confirm_popup(struct ncplane *n, const char *question, int yes_selected);

/* Strip Cc (ASCII/C1 controls) and Unicode Cf (BiDi / zero-width) characters
 * and invalid UTF-8 bytes, copying sanitized UTF-8 into out. */
void bh_sanitize(char *out, size_t out_size, const char *s);

/* Sanitize and clip UTF-8 string s to at most max_cols display columns using
 * wcwidth(), stepping only on valid UTF-8 boundaries. Returns bytes written. */
int  bh_utf8_fit(char *out, size_t out_size, const char *s, int max_cols);

/* Display column width of s after stripping Cc/Cf/invalid UTF-8. */
int  bh_display_width(const char *s);

#endif
