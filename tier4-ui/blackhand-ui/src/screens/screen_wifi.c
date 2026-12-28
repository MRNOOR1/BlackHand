/* Settings > Connectivity > WI-FI: the on/off row, then the networks in range,
 * the one in use first. W/S move, A or E: on/off, or join; D forgets a network
 * joined here (asks first); Q back.
 *   The password: digits multitap, * punctuation, E or # case, D deletes, A
 *   joins, Q back. */
#include <notcurses/notcurses.h>
#include <openssl/crypto.h>
#include <stdio.h>
#include <string.h>

#include "bh_skin.h"
#include "config.h"
#include "draw_utils.h"
#include "ui.h"
#include "services/multitap_service.h"
#include "services/theme_service.h"
#include "services/wifi_service.h"

#define LIST_ROW (CONTENT_START_ROW + 4)

static screen_id s_self;
static wifi_status_t s_status;
static wifi_net_t s_nets[WIFI_NETS_MAX], s_target;   /* s_target: the one a password or an answer is for */
static int s_count, s_selected, s_top;               /* s_selected 0 is the on/off row */
static int64_t s_poll_ms, s_scan_ms;
static enum { LIST, PASSWORD, FORGET } s_view;
static char s_password[64];
static const char *s_note;
static multitap_state s_mt;

static void close_password(void) {
    OPENSSL_cleanse(s_password, sizeof(s_password));
    multitap_init(&s_mt);
    s_note = NULL;
    s_view = LIST;
}

/* The list can change order between looks: the selection follows the network,
 * so A never acts on one the user didn't pick. */
static void look(void) {
    char picked[65] = "";
    int was_joining = s_status.joining;
    if (bh_now_ms() < s_poll_ms) return;
    s_poll_ms = bh_now_ms() + 1000;
    s_status = wifi_status();
    if (s_view != LIST) return;
    if (was_joining && s_status.failed && s_target.kind == WIFI_WPA2) {
        s_note = "NOT JOINED. PASSWORD?";
        s_view = PASSWORD;   /* as it was typed, to correct */
        return;
    }
    if (was_joining && !s_status.joining) close_password();
    if (bh_now_ms() >= s_scan_ms) {
        wifi_scan();
        s_scan_ms = bh_now_ms() + 10000;
    }
    if (s_selected > 0) snprintf(picked, sizeof(picked), "%s", s_nets[s_selected - 1].hex);
    s_count = s_status.on ? wifi_networks(s_nets) : 0;
    for (int i = 1; i < s_count; i++)
        if (!strcmp(s_nets[i].hex, s_status.hex)) {
            wifi_net_t in_use = s_nets[i];
            memmove(&s_nets[1], &s_nets[0], sizeof(s_nets[0]) * (size_t)i);
            s_nets[0] = in_use;
        }
    if (s_selected > s_count) s_selected = s_count;
    for (int i = 0; picked[0] && i < s_count; i++)
        if (!strcmp(s_nets[i].hex, picked)) s_selected = i + 1;
}

static const char *right_of(const wifi_net_t *n) {
    static const char *const BARS[] = { "|...", "||..", "|||.", "||||" };
    if (s_status.connected && !strcmp(n->hex, s_status.hex)) return "CONNECTED";
    if (n->kind == WIFI_OTHER) return "CAN'T JOIN";
    if (n->known) return "SAVED";
    if (n->kind == WIFI_OPEN) return "OPEN";
    return BARS[n->dbm > -55 ? 3 : n->dbm > -67 ? 2 : n->dbm > -78 ? 1 : 0];
}

static void screen_wifi_draw(struct ncplane *phone) {
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int width = INNER_WIDTH(cols), bottom = (int)rows - 3;
    char line[80];

    look();
    if (s_view == PASSWORD) {
        size_t n = strlen(s_password);
        bh_header(phone, "PASSWORD");
        bh_utf8_fit(line, sizeof(line), s_target.name, width);
        ghost_text(phone, CONTENT_START_ROW + 2, CONTENT_COL, theme_text_muted(), line);
        for (size_t at = 0, row = 0; at <= n; at += (size_t)width, row++) {
            snprintf(line, sizeof(line), "%.*s%s", width, s_password + at, n - at < (size_t)width ? "_" : "");
            ghost_text(phone, CONTENT_START_ROW + 4 + (int)row, CONTENT_COL, theme_text_primary(), line);
        }
        ghost_text(phone, CONTENT_START_ROW + 8, CONTENT_COL, theme_text_muted(),
                   s_mt.uppercase ? "A JOIN  E abc  D DELETE" : "A JOIN  E ABC  D DELETE");
        if (s_note)
            ghost_text(phone, CONTENT_START_ROW + 9, CONTENT_COL, theme_destruct_text(), s_note);
        ghost_softkeys(phone, "[Back]", "[Case]");
        return;
    }
    bh_header(phone, "WI-FI");
    if (!s_status.up) {
        ghost_text(phone, CONTENT_START_ROW + 2, CONTENT_COL, theme_text_muted(), "WI-FI UNAVAILABLE");
        ghost_softkeys(phone, "[Back]", "");
        return;
    }
    bh_list_item(phone, CONTENT_START_ROW + 2, CONTENT_COL, width, "WI-FI", s_status.on ? "ON" : "OFF",
                 s_selected == 0);
    if (s_status.on)
        ghost_text(phone, CONTENT_START_ROW + 3, CONTENT_COL,
                   s_status.failed ? theme_destruct_text() : theme_text_muted(),
                   s_status.joining ? "JOINING..." : s_status.failed ? "NOT JOINED"
                   : !s_status.connected ? "NOT CONNECTED" : s_status.ip[0] ? s_status.ip : "NO ADDRESS YET");
    else
        ghost_text(phone, CONTENT_START_ROW + 3, CONTENT_COL, theme_text_muted(), "ON AGAIN AT A RESTART");

    int visible = bottom - LIST_ROW, sel = s_selected - 1;
    if (sel < s_top) s_top = sel < 0 ? 0 : sel;
    if (sel >= s_top + visible) s_top = sel - visible + 1;
    for (int i = s_top; i < s_count && i < s_top + visible; i++)
        bh_list_item(phone, LIST_ROW + i - s_top, CONTENT_COL, width, s_nets[i].name, right_of(&s_nets[i]), i == sel);
    ghost_softkeys(phone, "[Back]", "[Select]");
    if (s_view == FORGET) {
        char name[48];
        bh_utf8_fit(name, sizeof(name), s_target.name, 14);
        snprintf(line, sizeof(line), "FORGET %s?", name);
        ghost_confirm_popup(phone, line, 1);
    }
}

static void password_input(uint32_t key) {
    s_note = NULL;
    if (key == KEY_SOFT_LEFT_ACTION) {
        close_password();
    } else if (key == KEY_SOFT_RIGHT_ACTION || key == '#') {
        multitap_toggle_case(&s_mt);
    } else if (key == KEY_ACTION_SECONDARY || key == NCKEY_BACKSPACE || key == 127) {
        multitap_backspace(&s_mt, 0, s_password);
    } else if (key == KEY_ACTION_PRIMARY || key == NCKEY_ENTER || key == '\n') {
        if (strlen(s_password) < 8) { s_note = "8 TO 63 CHARACTERS"; return; }
        wifi_join(&s_target, s_password);
        s_view = LIST;
        s_status.joining = 1;   /* so that a refusal at once asks again too */
    } else if ((key >= '0' && key <= '9') || key == '*') {
        multitap_apply_key(&s_mt, key, 0, s_password, sizeof(s_password));
    }
}

static screen_id screen_wifi_input(uint32_t key) {
    int accept = key == KEY_ACTION_PRIMARY || key == KEY_SOFT_RIGHT_ACTION || key == NCKEY_ENTER || key == '\n';

    s_poll_ms = 0;
    if (s_view == PASSWORD) { password_input(key); return s_self; }
    if (s_view == FORGET) {   /* [A] YES, anything else is no */
        if (accept) wifi_forget(s_target.hex);
        s_view = LIST;
        return s_self;
    }
    if (key == KEY_SOFT_LEFT_ACTION) return SCREEN_SETTINGS;
    if (!s_status.up || s_status.joining) return s_self;
    if (key == NCKEY_UP && s_selected > 0) s_selected--;
    if (key == NCKEY_DOWN && s_selected < s_count) s_selected++;
    if (s_selected == 0) {
        if (accept) wifi_power(!s_status.on);
        return s_self;
    }
    const wifi_net_t *n = &s_nets[s_selected - 1];
    if (accept && n->kind != WIFI_OTHER && !(s_status.connected && !strcmp(n->hex, s_status.hex))) {
        close_password();
        s_target = *n;
        if (n->kind == WIFI_WPA2 && !n->known) s_view = PASSWORD;
        else { wifi_join(n, NULL); s_status.joining = 1; }
    }
    if (key == KEY_ACTION_SECONDARY && n->saved) { s_target = *n; s_view = FORGET; }
    return s_self;
}

static const bh_screen_t s_screen = {
    .name     = "WI-FI",
    .order    = 5,
    .mount    = BH_MOUNT_SETTINGS_SUBMENU,
    .draw     = screen_wifi_draw,
    .input    = screen_wifi_input,
    .on_leave = close_password,
    .on_lock  = close_password,
    .on_wipe  = wifi_wipe,
};

__attribute__((constructor)) static void register_screen(void) {
    s_self = bh_register_screen(&s_screen);
}
