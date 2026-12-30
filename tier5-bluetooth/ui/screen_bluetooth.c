/* The Bluetooth screen: the on/off row, then MY DEVICES (paired) and DEVICES
 * (found by the scan that runs while this screen is open). blackhand-bt does
 * the work; the screen asks it once a second what changed.
 *   W/S move, A or E: on/off, connect, disconnect; D forgets a paired device;
 *   Q back to Connectivity. */
#include <notcurses/notcurses.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "ui.h"
#include "bh_skin.h"
#include "config.h"
#include "draw_utils.h"
#include "ipc.h"
#include "services/theme_service.h"

/* This screen's id, given when it registers with the UI below. */
static screen_id s_self;

#define MAX_DEVICES 40   /* as many as blackhand-bt lists */
#define LIST_ROW (CONTENT_START_ROW + 3)

typedef struct {
    char mac[18], name[64], state[8];
    int paired, connected;
} bt_device;

static bt_device s_devs[MAX_DEVICES];
static int s_count, s_powered, s_scanning, s_reachable;
static int s_selected;        /* 0 is the on/off row, n is s_devs[n - 1] */
static int s_top;             /* the first list line shown */
static int s_not_saved;
static char s_forget_mac[18], s_forget_name[64];   /* set while FORGET ...? is asked */
static long s_last_poll_ms = -1000000;

static long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static void copy(char *out, size_t size, const char *s) { snprintf(out, size, "%s", s ? s : ""); }

/* The list can change order between polls: the selection follows the device,
 * so A never acts on one the user didn't pick. */
static void poll_daemon(void) {
    char sel_mac[18] = "";
    if (s_selected > 0) copy(sel_mac, sizeof(sel_mac), s_devs[s_selected - 1].mac);

    cJSON *params = cJSON_CreateObject();
    cJSON_AddBoolToObject(params, "scan", 1);   /* keeps the scan going while we're shown */
    cJSON *r = ipc_call("bt", "bt.list", params, NULL);
    s_reachable = r != NULL;
    s_powered = cJSON_IsTrue(cJSON_GetObjectItem(r, "powered"));
    s_scanning = cJSON_IsTrue(cJSON_GetObjectItem(r, "scanning"));
    s_count = 0;
    cJSON *d;
    cJSON_ArrayForEach(d, cJSON_GetObjectItem(r, "devices")) {
        const char *mac = cJSON_GetStringValue(cJSON_GetObjectItem(d, "mac"));
        const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(d, "name"));
        if (!mac || !name || s_count == MAX_DEVICES || !s_powered) continue;
        bt_device *b = &s_devs[s_count++];
        copy(b->mac, sizeof(b->mac), mac);
        copy(b->name, sizeof(b->name), name);
        copy(b->state, sizeof(b->state), cJSON_GetStringValue(cJSON_GetObjectItem(d, "state")));
        b->paired = cJSON_IsTrue(cJSON_GetObjectItem(d, "paired"));
        b->connected = cJSON_IsTrue(cJSON_GetObjectItem(d, "connected"));
    }
    cJSON_Delete(r);

    if (s_selected > s_count) s_selected = s_count;
    for (int i = 0; sel_mac[0] && i < s_count; i++)
        if (!strcmp(s_devs[i].mac, sel_mac)) s_selected = i + 1;
}

/* Answers at once; the device shows "..." until blackhand-bt is done. */
static void act(const char *method, const char *mac) {
    cJSON *params = cJSON_CreateObject();
    cJSON_AddStringToObject(params, "mac", mac);
    cJSON_Delete(ipc_call("bt", method, params, NULL));
    s_last_poll_ms = -1000000;
}

static void set_power(int on) {
    cJSON *params = cJSON_CreateObject();
    cJSON_AddBoolToObject(params, "on", on);
    cJSON *r = ipc_call("bt", "bt.power", params, NULL);
    s_not_saved = r == NULL;   /* after a reboot it would be back as it was */
    cJSON_Delete(r);
    s_last_poll_ms = -1000000;
}

/* The first `max` characters of a UTF-8 name. */
static void fit(char *out, size_t size, const char *s, int max) {
    size_t i = 0;
    int chars = 0;
    while (s[i] && i + 1 < size) {
        if (((unsigned char)s[i] & 0xC0) != 0x80 && chars++ == max) break;
        i++;
    }
    memcpy(out, s, i);
    out[i] = '\0';
}

static const char *status(const bt_device *d) {
    if (!strcmp(d->state, "busy")) return "...";
    if (!strcmp(d->state, "failed")) return "FAILED";
    return d->connected ? "CONNECTED" : "";
}

/* Headers and devices under the on/off row, scrolled to keep the selection
 * (and the header above it) in view. */
static void draw_list(struct ncplane *phone, int bottom, int width) {
    struct { const char *header; int dev; } lines[MAX_DEVICES + 2];
    int n = 0, sel_line = -1, paired = 0;

    while (paired < s_count && s_devs[paired].paired) paired++;
    if (paired) lines[n++].header = "MY DEVICES";
    for (int i = 0; i < s_count; i++) {
        if (i == paired) lines[n++].header = s_scanning ? "DEVICES ..." : "DEVICES";
        if (i + 1 == s_selected) sel_line = n;
        lines[n].header = NULL;
        lines[n++].dev = i;
    }
    if (paired == s_count) lines[n++].header = s_scanning ? "DEVICES ..." : "DEVICES";

    int visible = bottom - LIST_ROW;
    if (sel_line < 0) s_top = 0;
    else if (sel_line - 1 < s_top) s_top = sel_line - 1;
    else if (sel_line >= s_top + visible) s_top = sel_line - visible + 1;
    if (s_top < 0) s_top = 0;

    for (int l = s_top; l < n && LIST_ROW + l - s_top < bottom; l++) {
        int row = LIST_ROW + l - s_top;
        if (lines[l].header) {
            ghost_text(phone, row, CONTENT_COL, theme_text_muted(), lines[l].header);
            continue;
        }
        const bt_device *d = &s_devs[lines[l].dev];
        const char *right = status(d);
        char name[64];
        fit(name, sizeof(name), d->name, width - 3 - (int)strlen(right));
        bh_list_item(phone, row, CONTENT_COL, width, name, right, l == sel_line);
    }
}

static void screen_bluetooth_draw(struct ncplane *phone) {
    if (now_ms() - s_last_poll_ms >= 1000) {
        poll_daemon();
        s_last_poll_ms = now_ms();
    }
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int bottom = (int)rows - 3;   /* ghost_softkeys draws its rule here */
    int width = INNER_WIDTH(cols);

    ncplane_set_fg_rgb(phone, theme_text_primary());
    ncplane_set_bg_rgb(phone, theme_bg());
    ncplane_putstr_yx(phone, CONTENT_START_ROW, CONTENT_COL, "BLUETOOTH");
    const char *rule = theme_rule_glyph();
    ghost_hline(phone, CONTENT_START_ROW + 1, CONTENT_COL, width, (rule && rule[0]) ? rule : "-",
                theme_text_muted());

    if (!s_reachable) {
        ghost_text(phone, CONTENT_START_ROW + 2, CONTENT_COL, theme_text_muted(), "BLUETOOTH UNAVAILABLE");
        ghost_softkeys(phone, "[Back]", "");
        return;
    }
    bh_list_item(phone, CONTENT_START_ROW + 2, CONTENT_COL, width, "BLUETOOTH",
                 s_powered ? "ON" : "OFF", s_selected == 0);
    if (s_powered) draw_list(phone, bottom, width);
    if (s_not_saved)
        ghost_text(phone, bottom - 1, CONTENT_COL, theme_destruct_text(), "ON/OFF NOT SAVED");
    ghost_softkeys(phone, "[Back]", "[Select]");
    if (s_forget_mac[0]) {
        char question[80], name[64];
        fit(name, sizeof(name), s_forget_name, 14);
        snprintf(question, sizeof(question), "FORGET %s?", name);
        ghost_confirm_popup(phone, question, 1);
    }
}

static screen_id screen_bluetooth_input(uint32_t key) {
    int accept = key == KEY_ACTION_PRIMARY || key == KEY_SOFT_RIGHT_ACTION ||
                 key == NCKEY_ENTER || key == '\n';
    const bt_device *sel = s_selected > 0 ? &s_devs[s_selected - 1] : NULL;

    if (s_forget_mac[0]) {   /* [A] YES, anything else is no */
        if (accept) act("bt.forget", s_forget_mac);
        s_forget_mac[0] = '\0';
        return s_self;
    }
    if (key == KEY_SOFT_LEFT_ACTION) return SCREEN_SETTINGS;
    if (key == NCKEY_UP && s_selected > 0) s_selected--;
    if (key == NCKEY_DOWN && s_selected < s_count) s_selected++;
    if (accept && s_reachable) {
        if (!sel) set_power(!s_powered);
        else if (strcmp(sel->state, "busy")) act(sel->connected ? "bt.disconnect" : "bt.connect", sel->mac);
    }
    if (key == KEY_ACTION_SECONDARY && sel && sel->paired && strcmp(sel->state, "busy")) {
        copy(s_forget_mac, sizeof(s_forget_mac), sel->mac);
        copy(s_forget_name, sizeof(s_forget_name), sel->name);
    }
    return s_self;
}

static const bh_screen_t s_screen = {
    .name  = "BLUETOOTH",
    .order = 10,
    .mount = BH_MOUNT_SETTINGS_SUBMENU,
    .draw  = screen_bluetooth_draw,
    .input = screen_bluetooth_input,
};

__attribute__((constructor)) static void register_screen(void) {
    s_self = bh_register_screen(&s_screen);
}
