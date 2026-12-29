#include <notcurses/notcurses.h>
#include <openssl/crypto.h>
#include <ctype.h>
#include <time.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "ui.h"
#include "config.h"
#include "draw_utils.h"
#include "bh_skin.h"
#include "services/theme_service.h"
#include "services/settings_service.h"
#include "services/pin_service.h"

#define MAX_HOME_ITEMS 16

typedef struct {
    const char *label;
    screen_id   target;
    const char *badge;
} menu_item;

static int selected = 0;
static int hw_exit_armed = 0;
static int64_t hw_exit_arm_ms = 0; /* CLOCK_MONOTONIC ms */
static int hw_pin_prompt = 0;
static char hw_pin_buf[8] = {0};
static int hw_pin_len = 0;
static char hw_pin_error[32] = {0};

static int build_menu(menu_item *out, int max)
{
    screen_id ids[MAX_HOME_ITEMS];
    const bh_screen_t *descs[MAX_HOME_ITEMS];
    int n = bh_screens_for_mount(BH_MOUNT_HOME_MENU, ids, descs, max - 1);
    for (int i = 0; i < n; i++) {
        out[i].label  = descs[i]->name;
        out[i].target = ids[i];
        out[i].badge  = descs[i]->badge ? descs[i]->badge() : NULL;
    }
    out[n].label  = "SETTINGS";
    out[n].target = SCREEN_SETTINGS;
    out[n].badge  = NULL;
    return n + 1;
}

void screen_home_on_lock(void)
{
    OPENSSL_cleanse(hw_pin_buf, sizeof(hw_pin_buf));
    hw_pin_len = 0;
    hw_pin_prompt = 0;
    hw_pin_error[0] = '\0';
    hw_exit_armed = 0;
}

static void draw_hand_white(struct ncplane *phone)
{
    int64_t now_ms = bh_now_ms();
    if (hw_exit_armed && now_ms - hw_exit_arm_ms > 2000)
        hw_exit_armed = 0;

    time_t now = time(NULL);
    struct tm tm_now;
    char tbuf[16] = "00:00", date[40] = "";
    if (localtime_r(&now, &tm_now)) {
        snprintf(tbuf, sizeof(tbuf), "%02d:%02d", tm_now.tm_hour, tm_now.tm_min);
        strftime(date, sizeof(date), "%A %-d %B", &tm_now);
        for (char *c = date; *c; c++) *c = (char)toupper((unsigned char)*c);
    }

    ghost_text(phone, CONTENT_START_ROW + 2, CONTENT_COL, theme_text_muted(), "HAND WHITE MODE");
    ghost_text(phone, CONTENT_START_ROW + 4, CONTENT_COL, theme_text_primary(), tbuf);
    ghost_text(phone, CONTENT_START_ROW + 5, CONTENT_COL, theme_text_muted(), date);

    if (hw_pin_prompt) {
        int top = 0, left = 0;
        ghost_popup_box(phone, HOME_PIN_POPUP_WIDTH, HOME_PIN_POPUP_HEIGHT, &top, &left);
        ghost_text(phone, top + UI_POPUP_TITLE_ROW_OFFSET, left + UI_POPUP_TEXT_INSET_X,
                   theme_text_primary(), "ENTER PIN");
        char dots[8] = "----";
        for (int i = 0; i < hw_pin_len && i < 4; i++) dots[i] = '*';
        ghost_text(phone, top + UI_POPUP_INPUT_ROW_OFFSET, left + UI_POPUP_TEXT_INSET_X,
                   theme_text_primary(), dots);

        const char *err = NULL;
        char live_err[32];
        if (!pin_service_ready()) {
            err = "STORAGE UNAVAILABLE";
        } else {
            int lockout = pin_service_lockout_remaining_sec();
            if (lockout > 0) {
                snprintf(live_err, sizeof(live_err), "LOCKED %ds", lockout);
                err = live_err;
            } else {
                if (strncmp(hw_pin_error, "LOCKED ", 7) == 0) hw_pin_error[0] = '\0';
                if (hw_pin_error[0]) err = hw_pin_error;
            }
        }
        if (err)
            ghost_text(phone, top + UI_POPUP_INPUT_ROW_OFFSET + 1,
                       left + UI_POPUP_TEXT_INSET_X, theme_destruct_text(), err);
        ghost_softkeys(phone, "[Cancel]", "");
    } else {
        menu_item items[MAX_HOME_ITEMS];   /* what waits: "2 MISSED", "3 NEW" */
        int count = build_menu(items, MAX_HOME_ITEMS), row = CONTENT_START_ROW + 7;
        for (int i = 0; i < count && row < CONTENT_START_ROW + 9; i++)
            if (items[i].badge)
                ghost_label_value(phone, row++, CONTENT_COL, CONTENT_COL + 10, items[i].label, items[i].badge);
        ghost_text(phone, CONTENT_START_ROW + 9, CONTENT_COL, theme_text_muted(),
                   hw_exit_armed ? "PRESS E NOW" : "Q THEN E TO EXIT");
        ghost_softkeys(phone, NULL, NULL);
    }
}

void screen_home_draw(struct ncplane *phone)
{
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    if (rows < HOME_MIN_ROWS || cols < HOME_MIN_COLS) {
        ncplane_putstr_yx(phone, 2, 2, TEXT_TOO_SMALL);
        return;
    }

    if (settings_service_get_bool(SETTINGS_KEY_HAND_WHITE)) {
        draw_hand_white(phone);
        return;
    }

    menu_item items[MAX_HOME_ITEMS];
    int item_count = build_menu(items, MAX_HOME_ITEMS);
    if (selected < 0) selected = 0;
    if (selected >= item_count) selected = item_count - 1;

    int col     = 3;
    int width   = (int)cols - 6;
    int start   = CONTENT_START_ROW;
    int footer  = (int)rows - 3;
    int spacing = ((footer - start) >= item_count * 2) ? 2 : 1;

    for (int i = 0; i < item_count; i++) {
        int row = start + i * spacing;
        if (row >= (int)rows - 3) break;
        bh_list_item(phone, row, col, width, items[i].label, items[i].badge, i == selected);
    }

    ghost_softkeys(phone, NULL, NULL);
}

screen_id screen_home_input(uint32_t key)
{
    if (settings_service_get_bool(SETTINGS_KEY_HAND_WHITE)) {
        /* This device has no RTC (wall clock jumps on correction), so the
         * 2-second exit-arm window is measured off CLOCK_MONOTONIC, not time(NULL). */
        int64_t now_ms = bh_now_ms();

        if (hw_pin_prompt) {
            if (key == KEY_SOFT_LEFT_ACTION) {
                screen_home_on_lock();
                return SCREEN_HOME;
            }
            if (key == NCKEY_BACKSPACE || key == 127 || key == KEY_ACTION_SECONDARY) {
                if (hw_pin_len > 0) { hw_pin_len--; hw_pin_buf[hw_pin_len] = '\0'; }
                hw_pin_error[0] = '\0';
                return SCREEN_HOME;
            }
            if (key >= '0' && key <= '9') {
                hw_pin_error[0] = '\0';
                if (hw_pin_len < 4) {
                    hw_pin_buf[hw_pin_len++] = (char)key;
                    hw_pin_buf[hw_pin_len] = '\0';
                }
                if (hw_pin_len == 4) {
                    if (pin_service_verify(hw_pin_buf)) {
                        settings_service_set_bool(SETTINGS_KEY_HAND_WHITE, false);
                        theme_service_sync_from_settings();
                        screen_home_on_lock();
                    } else {
                        pin_format_failure(hw_pin_error, sizeof(hw_pin_error));
                        OPENSSL_cleanse(hw_pin_buf, sizeof(hw_pin_buf));
                        hw_pin_len = 0;
                    }
                }
            }
            return SCREEN_HOME;
        }

        if (hw_exit_armed && now_ms - hw_exit_arm_ms > 2000) hw_exit_armed = 0;

        if (key == KEY_SOFT_LEFT_ACTION) {
            hw_exit_armed = 1; hw_exit_arm_ms = now_ms;
            return SCREEN_HOME;
        }
        if ((key == KEY_SOFT_RIGHT_ACTION) && hw_exit_armed) {
            OPENSSL_cleanse(hw_pin_buf, sizeof(hw_pin_buf));
            hw_pin_prompt = 1; hw_exit_armed = 0;
            hw_pin_len = 0; hw_pin_error[0] = '\0';
            return SCREEN_HOME;
        }
        return SCREEN_HOME;
    }

    menu_item items[MAX_HOME_ITEMS];
    int item_count = build_menu(items, MAX_HOME_ITEMS);
    if (selected < 0) selected = 0;
    if (selected >= item_count) selected = item_count - 1;

    switch (key) {
    case NCKEY_UP:
        if (selected > 0) selected--;
        return SCREEN_HOME;
    case NCKEY_DOWN:
        if (selected < item_count - 1) selected++;
        return SCREEN_HOME;
    case NCKEY_ENTER:
    case '\n':
    case KEY_SOFT_RIGHT_ACTION:   /* E = open selected app */
    case KEY_ACTION_PRIMARY:      /* A = accept/open (consistent with A=confirm) */
        return items[selected].target;
    case KEY_ACTION_SECONDARY:    /* D unused on Home */
        return SCREEN_HOME;
    default:
        /* Number keys open the menu items in order (1 = the first). Home
         * only: inside an app digits are dial, multitap or PIN input. */
        if (key >= '1' && key <= (uint32_t)('0' + item_count))
            return items[key - '1'].target;
        return SCREEN_HOME;
    }
}
