#include "draw_utils.h"
#include "config.h"
#include "bh_skin.h"
#include "services/theme_service.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static int is_cf_codepoint(uint32_t cp) {
    return (cp >= 0x200B && cp <= 0x200F) ||
           (cp >= 0x202A && cp <= 0x202E) ||
           (cp >= 0x2060 && cp <= 0x206F) ||
           cp == 0xFEFF;
}

static int decode_utf8(const unsigned char *p, uint32_t *out_cp, size_t *out_len) {
    unsigned char b0 = p[0];
    if (b0 < 0x80) {
        *out_cp = b0;
        *out_len = 1;
        return 1;
    }
    if ((b0 & 0xE0) == 0xC0 && b0 >= 0xC2) {
        unsigned char b1 = p[1];
        if ((b1 & 0xC0) != 0x80) return 0;
        *out_cp = ((uint32_t)(b0 & 0x1F) << 6) | (uint32_t)(b1 & 0x3F);
        *out_len = 2;
        return 1;
    }
    if ((b0 & 0xF0) == 0xE0) {
        unsigned char b1 = p[1], b2 = p[2];
        if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80) return 0;
        uint32_t cp = ((uint32_t)(b0 & 0x0F) << 12) |
                      ((uint32_t)(b1 & 0x3F) << 6) |
                      (uint32_t)(b2 & 0x3F);
        if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
        *out_cp = cp;
        *out_len = 3;
        return 1;
    }
    if ((b0 & 0xF8) == 0xF0 && b0 <= 0xF4) {
        unsigned char b1 = p[1], b2 = p[2], b3 = p[3];
        if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80 || (b3 & 0xC0) != 0x80) return 0;
        uint32_t cp = ((uint32_t)(b0 & 0x07) << 18) |
                      ((uint32_t)(b1 & 0x3F) << 12) |
                      ((uint32_t)(b2 & 0x3F) << 6) |
                      (uint32_t)(b3 & 0x3F);
        if (cp < 0x10000 || cp > 0x10FFFF) return 0;
        *out_cp = cp;
        *out_len = 4;
        return 1;
    }
    return 0;
}

static int utf8_process(char *out, size_t out_size, const char *s, int max_cols, int *out_cols) {
    size_t pos = 0;
    int cols = 0;

    if (out && out_size > 0) out[0] = '\0';
    if (!s || max_cols <= 0) {
        if (out_cols) *out_cols = 0;
        return 0;
    }

    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        uint32_t cp = 0;
        size_t clen = 0;
        if (!decode_utf8(p, &cp, &clen)) {
            p++;
            continue;
        }
        p += clen;
        if (cp < 0x20 || (cp >= 0x7F && cp <= 0x9F) || is_cf_codepoint(cp))
            continue;

        int w = 1;
        if (cp >= 0xA0) {
            int wc = wcwidth((wchar_t)cp);
            w = (wc >= 0) ? wc : 1;
        }
        if (w > 0 && cols > max_cols - w) break;
        if (out) {
            if (pos + clen >= out_size) break;
            memcpy(out + pos, p - clen, clen);
            pos += clen;
        }
        cols += w;
    }

    if (out && out_size > 0) out[pos] = '\0';
    if (out_cols) *out_cols = cols;
    return (int)pos;
}

void bh_sanitize(char *out, size_t out_size, const char *s) {
    if (!out || out_size == 0) return;
    utf8_process(out, out_size, s, INT_MAX, NULL);
}

int bh_utf8_fit(char *out, size_t out_size, const char *s, int max_cols) {
    if (!out || out_size == 0) return 0;
    return utf8_process(out, out_size, s, max_cols, NULL);
}

int bh_display_width(const char *s) {
    int cols = 0;
    utf8_process(NULL, 0, s, INT_MAX, &cols);
    return cols;
}

void ghost_set(struct ncplane *n, uint32_t fg) {
    ncplane_set_fg_rgb(n, fg);
    ncplane_set_bg_rgb(n, theme_bg());
}

void ghost_text(struct ncplane *n, int row, int col,
                uint32_t colour, const char *text) {
    ghost_set(n, colour);
    ncplane_putstr_yx(n, row, col, text);
}

void ghost_hline(struct ncplane *n, int row, int col,
                 int length, const char *glyph, uint32_t colour) {
    ghost_set(n, colour);
    for (int i = 0; i < length; i++) {
        ncplane_putstr_yx(n, row, col + i, glyph);
    }
}

void ghost_fill_rect(struct ncplane *n,
                     int row, int col, int h, int w,
                     char ch, uint32_t fg, uint32_t bg) {
    ncplane_set_fg_rgb(n, fg);
    ncplane_set_bg_rgb(n, bg);
    for (int r = 0; r < h; r++) {
        for (int c = 0; c < w; c++) {
            ncplane_putchar_yx(n, row + r, col + c, ch);
        }
    }
}

void ghost_label_value(struct ncplane *n,
                       int row, int label_col, int value_col,
                       const char *label, const char *value) {
    ghost_text(n, row, label_col, theme_text_muted(), label);
    ghost_text(n, row, value_col, theme_text_primary(), value);
}

/* Functional actions remain visible in every theme. */
void ghost_softkeys(struct ncplane *n, const char *left_label, const char *right_label) {
    bh_footer(n);
    if (!left_label && !right_label) return;
    unsigned rows, cols; ncplane_dim_yx(n, &rows, &cols);
    int available = (int)cols - 2 * CONTENT_COL;
    if (available < 4 || rows < 3) return;
    int half = available / 2;
    char left[64], right[64];
    bh_utf8_fit(left, sizeof(left), left_label ? left_label : "", half);
    bh_utf8_fit(right, sizeof(right), right_label ? right_label : "", half);
    ghost_fill_rect(n, (int)rows - 2, CONTENT_COL, 1, available, ' ', theme_text_primary(), theme_bg());
    ghost_text(n, (int)rows - 2, CONTENT_COL, theme_text_primary(), left);
    ghost_text(n, (int)rows - 2, (int)cols - CONTENT_COL - bh_display_width(right), theme_text_primary(), right);
}

void ghost_popup_box(struct ncplane *n, int w, int h, int *out_top, int *out_left) {
    unsigned rows, cols;
    ncplane_dim_yx(n, &rows, &cols);
    if (w > (int)cols - 2) w = (int)cols - 2;
    if (w < 4) w = 4;
    if (h > (int)rows - 4) h = (int)rows - 4;
    if (h < 3) h = 3;

    int top = ((int)rows - h) / 2;
    int left = ((int)cols - w) / 2;
    if (top < UI_POPUP_MIN_TOP) top = UI_POPUP_MIN_TOP;
    if (left < UI_POPUP_MIN_LEFT) left = UI_POPUP_MIN_LEFT;

    ghost_fill_rect(n, top, left, h, w, ' ', theme_text_primary(), theme_bg());

    ghost_set(n, theme_border());
    ncplane_putstr_yx(n, top, left, "┌");
    ncplane_putstr_yx(n, top, left + w - 1, "┐");
    ncplane_putstr_yx(n, top + h - 1, left, "└");
    ncplane_putstr_yx(n, top + h - 1, left + w - 1, "┘");
    for (int x = left + 1; x < left + w - 1; x++) {
        ncplane_putstr_yx(n, top, x, "─");
        ncplane_putstr_yx(n, top + h - 1, x, "─");
    }
    for (int y = top + 1; y < top + h - 1; y++) {
        ncplane_putstr_yx(n, y, left, "│");
        ncplane_putstr_yx(n, y, left + w - 1, "│");
    }

    if (out_top) *out_top = top;
    if (out_left) *out_left = left;
}

void ghost_confirm_popup(struct ncplane *n, const char *question, int yes_selected) {
    unsigned rows, cols;
    ncplane_dim_yx(n, &rows, &cols);
    int content_h = (int)rows - CONTENT_START_ROW - 3;
    int content_w = INNER_WIDTH(cols);
    if (content_h > 0 && content_w > 0)
        ghost_fill_rect(n, CONTENT_START_ROW, CONTENT_COL, content_h, content_w,
                        ' ', theme_text_primary(), theme_bg());

    int w = (int)cols - 2;
    if (w > 28) w = 28;
    if (w < 21) w = 21;
    int top = 0, left = 0;
    ghost_popup_box(n, w, 5, &top, &left);

    (void)yes_selected;
    char qbuf[64];
    bh_utf8_fit(qbuf, sizeof(qbuf), question ? question : "Are you sure?", w - 4);
    ghost_text(n, top + 1, left + 2, theme_text_primary(), qbuf);
    ghost_text(n, top + 3, left + 2,  theme_affirm_border(), "[A] YES");
    ghost_text(n, top + 3, left + 14, theme_text_muted(),    "[Q] NO");
    ghost_softkeys(n, NULL, NULL);
}
