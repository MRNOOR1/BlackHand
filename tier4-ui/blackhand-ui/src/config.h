/* The UI's fixed numbers: panel size, layout, text, settings keys and the
 * key bindings. */
#ifndef BLACKHAND_CONFIG_H
#define BLACKHAND_CONFIG_H

#include <notcurses/notcurses.h>

/* ── Panel ──────────────────────────────────────────────────────────────── */
/* 240x280 px in the VGA8x16 console font: 30 columns by 17 rows, using 272
 * of the 280 rows (S30-display paints the strip below). */
#define PHONE_COLS        30
#define PHONE_SCREEN_ROWS 17

/* ── Layout ─────────────────────────────────────────────────────────────── */
#define FRAME_MIN_ROWS    3
#define FRAME_MIN_COLS    10

#define STATUS_ROW         1

#define CONTENT_START_ROW  3
#define CONTENT_COL        2
#define FOOTER_ROW_OFFSET  2
#define INNER_WIDTH(cols)  ((int)(cols) - 2 * CONTENT_COL)

#define HOME_MIN_ROWS          6
#define HOME_MIN_COLS          20

#define UI_POPUP_MIN_TOP          3
#define UI_POPUP_MIN_LEFT         1
#define UI_POPUP_TEXT_INSET_X     2
#define UI_POPUP_TITLE_ROW_OFFSET 1
#define UI_POPUP_INPUT_ROW_OFFSET 3
#define UI_POPUP_HINT_ROW_OFFSET  5

/* At most 28 wide: a 1-column margin each side of the 30-column panel, which
 * also keeps popups clear of its rounded corners. */
#define SETTINGS_PIN_POPUP_WIDTH    28
#define SETTINGS_PIN_POPUP_HEIGHT   7
#define HOME_PIN_POPUP_WIDTH        28
#define HOME_PIN_POPUP_HEIGHT       6

/* ── Text ───────────────────────────────────────────────────────────────── */
#define TEXT_TOO_SMALL    "Too small"
#define MENU_CURSOR       ">"
#define MENU_CURSOR_BLANK ""

/* ── Settings (kept in storage, see settings_service.c) ─────────────────── */
#define SETTINGS_KEY_NIGHT_MODE  "night_mode"
#define SETTINGS_KEY_HAND_WHITE  "hand_white"
#define SETTINGS_KEY_TIMEOUT_SEC "timeout_sec"
#define SETTINGS_KEY_SILENT      "silent"    /* the modem daemon reads these two */
#define SETTINGS_KEY_RINGER      "ringer"    /* 1 low, 2 medium, 3 high */

#define SETTINGS_DEFAULT_NIGHT_MODE  0
#define SETTINGS_DEFAULT_HAND_WHITE  0
#define SETTINGS_DEFAULT_TIMEOUT_SEC 60
#define SETTINGS_MIN_TIMEOUT_SEC     15
#define SETTINGS_MAX_TIMEOUT_SEC     600
#define SETTINGS_DEFAULT_RINGER      3

/* ── Controls ───────────────────────────────────────────────────────────── */
/* Screens compare keys against these logical actions. They sit in the
 * Unicode Private Use Area, so no real keystroke can collide with them.
 * main.c's normalize_control_key() maps W S A D Q E and the alternates below
 * onto them; digits and every other key pass through unchanged. */
#define KEY_SOFT_LEFT_ACTION  0xE001u  /* Q — back / cancel              */
#define KEY_SOFT_RIGHT_ACTION 0xE002u  /* E — open / save / options      */
#define KEY_ACTION_PRIMARY    0xE003u  /* A — call, send, answer         */
#define KEY_ACTION_SECONDARY  0xE004u  /* D — reject, delete, hang up    */

/* Host-keyboard alternates. HOME and PGUP too, because some terminals send
 * F1 and F3 as those. */
#define KEY_BIND_SOFT_LEFT_ALT_1  NCKEY_HOME
#define KEY_BIND_SOFT_LEFT_ALT_2  NCKEY_F01
#define KEY_BIND_SOFT_RIGHT_ALT_1 NCKEY_PGUP
#define KEY_BIND_SOFT_RIGHT_ALT_2 NCKEY_F03

#define KEY_BIND_ACTION_PRIMARY_ALT   NCKEY_F04
#define KEY_BIND_ACTION_SECONDARY_ALT NCKEY_F06

#define KEY_BIND_UP_ALT   NCKEY_F02
#define KEY_BIND_DOWN_ALT NCKEY_F05

#endif /* BLACKHAND_CONFIG_H */
