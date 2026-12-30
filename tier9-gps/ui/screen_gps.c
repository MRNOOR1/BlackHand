/* GPS: where the phone is, from the modem's receiver (the modem daemon).
 *   A or E turns it on or off, Q home. It stays on when you leave: home then
 *   shows ON next to GPS. */
#include <math.h>
#include <notcurses/notcurses.h>
#include <stdint.h>
#include <stdio.h>

#include "ui.h"
#include "bh_skin.h"
#include "config.h"
#include "draw_utils.h"
#include "ipc.h"
#include "services/theme_service.h"

static screen_id s_self;

#define ROW (CONTENT_START_ROW + 2)
#define FRESH_S 6   /* the daemon looks every 2 s: older means it lost the satellites */

static struct {
    int reachable, present, on, seconds;
    int age;            /* of the position in seconds; -1: none yet */
    double lat, lon, altitude, speed;
} s;
static int64_t s_asked_ms = -1000000;
static int64_t s_note_until;   /* it didn't turn on or off */

static double num(cJSON *o, const char *key) {
    cJSON *v = cJSON_GetObjectItem(o, key);
    return cJSON_IsNumber(v) ? v->valuedouble : 0;
}

static void ask(int max_age_ms) {
    if (bh_now_ms() - s_asked_ms < max_age_ms) return;
    cJSON *r = ipc_call("modem", "status", NULL, NULL), *g = cJSON_GetObjectItem(r, "gps");
    s.reachable = r != NULL;
    s.present = cJSON_IsTrue(cJSON_GetObjectItem(r, "present"));
    s.on = cJSON_IsTrue(cJSON_GetObjectItem(g, "on"));
    s.seconds = (int)num(g, "seconds");
    s.age = cJSON_GetObjectItem(g, "age") ? (int)num(g, "age") : -1;
    s.lat = num(g, "lat");
    s.lon = num(g, "lon");
    s.altitude = num(g, "altitude");
    s.speed = num(g, "speed");
    cJSON_Delete(r);
    s_asked_ms = bh_now_ms();
}

static void screen_gps_draw(struct ncplane *n) {
    char text[32];
    uint32_t muted = theme_text_muted(), bright = theme_text_primary();

    ask(1000);
    bh_header(n, "GPS");
    if (!s.present) {
        ghost_text(n, ROW, CONTENT_COL, muted, s.reachable ? "NO MODEM" : "PHONE UNAVAILABLE");
        ghost_softkeys(n, "[Back]", NULL);
        return;
    }
    if (!s.on) {
        ghost_text(n, ROW, CONTENT_COL, bright, "OFF");
        ghost_text(n, ROW + 2, CONTENT_COL, muted, "Finds where you are from");
        ghost_text(n, ROW + 3, CONTENT_COL, muted, "satellites. Sends nothing.");
        ghost_text(n, ROW + 4, CONTENT_COL, muted, "Uses the battery while on.");
    } else {
        if (s.age >= 0 && s.age < FRESH_S) snprintf(text, sizeof(text), "HERE");
        else snprintf(text, sizeof(text), "SEARCHING %d:%02d", (s.age < 0 ? s.seconds : s.age) / 60,
                      (s.age < 0 ? s.seconds : s.age) % 60);
        ghost_text(n, ROW, CONTENT_COL, bright, text);
        if (s.age < 0) {
            ghost_text(n, ROW + 2, CONTENT_COL, muted, "Go outside, in the open.");
            ghost_text(n, ROW + 3, CONTENT_COL, muted, "It can take some minutes.");
        } else {
            uint32_t colour = s.age < FRESH_S ? bright : muted;   /* muted: where it was */
            snprintf(text, sizeof(text), "%9.5f %c", fabs(s.lat), s.lat < 0 ? 'S' : 'N');
            ghost_text(n, ROW + 2, CONTENT_COL, colour, text);
            snprintf(text, sizeof(text), "%9.5f %c", fabs(s.lon), s.lon < 0 ? 'W' : 'E');
            ghost_text(n, ROW + 3, CONTENT_COL, colour, text);
            snprintf(text, sizeof(text), "%.0f m", s.altitude);
            ghost_label_value(n, ROW + 5, CONTENT_COL, CONTENT_COL + 8, "HEIGHT", text);
            snprintf(text, sizeof(text), "%.0f km/h", s.speed);
            ghost_label_value(n, ROW + 6, CONTENT_COL, CONTENT_COL + 8, "SPEED", text);
        }
    }
    if (bh_now_ms() < s_note_until) ghost_text(n, ROW + 8, CONTENT_COL, theme_destruct_text(), "NOT DONE, TRY AGAIN");
    ghost_softkeys(n, "[Back]", s.on ? "[Turn off]" : "[Turn on]");
}

static screen_id screen_gps_input(uint32_t key) {
    if (key == KEY_SOFT_LEFT_ACTION) return SCREEN_HOME;
    if (key != KEY_ACTION_PRIMARY && key != KEY_SOFT_RIGHT_ACTION && key != NCKEY_ENTER && key != '\n') return s_self;
    if (!s.present) return s_self;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddBoolToObject(p, "on", !s.on);
    cJSON *r = ipc_call("modem", "gps", p, NULL);
    if (!r) s_note_until = bh_now_ms() + 3000;
    cJSON_Delete(r);
    ask(0);
    return s_self;
}

static const char *screen_gps_badge(void) {
    ask(2000);
    return s.on ? "ON" : NULL;
}

static const bh_screen_t s_screen = {
    .name  = "GPS",
    .order = 70,
    .mount = BH_MOUNT_HOME_MENU,
    .draw  = screen_gps_draw,
    .input = screen_gps_input,
    .badge = screen_gps_badge,
};

__attribute__((constructor)) static void register_screen(void) {
    s_self = bh_register_screen(&s_screen);
}
