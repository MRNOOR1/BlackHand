/* PHONE: dial, answer and talk, through the modem daemon (tier 7).
 *   Idle: digits * # + type a number, D deletes one, A calls it, E saves it
 *   as a contact (or messages a contact), Q home. With nothing typed, W/S
 *   pick a recent call: A calls back, E as above, D deletes it (asks first).
 *   A SIM asking for its PIN takes the digits instead, and A enters it.
 *   A call comes to the front from any screen, the lock screen too:
 *   A answers, D rejects or hangs up, Q mutes, E speaker or earpiece,
 *   W/S volume, digits send tones.
 * Home shows the missed calls since PHONE was last open. */
#include <ctype.h>
#include <notcurses/notcurses.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ui.h"
#include "bh_skin.h"
#include "config.h"
#include "draw_utils.h"
#include "ipc.h"
#include "phone.h"
#include "services/theme_service.h"

static screen_id s_self;

#define RECENT_MAX  30
#define ROW_MAIN    (CONTENT_START_ROW + 2)

static char s_typed[NUMBER_MAX + 1];   /* the number, or the SIM PIN */
static char s_tones[NUMBER_MAX + 1];   /* digits sent during this call */
static int s_volume = -1;              /* -1 until changed here: the modem doesn't say */
static int s_call_seen;                /* phone_status()->calls when last looked */
static int64_t s_note_until;
static char s_note[24];                /* why the last action failed */
static int s_asking_delete;

static struct { char number[24], right[24]; double ts; int missed; } s_recent[RECENT_MAX];
static int s_recent_n, s_recent_loaded, s_selected, s_top;

/* Missed calls newer than this are new: phone.calls_seen in storage. */
static double s_seen = -1;
static char s_badge[16];
static int64_t s_badge_ms = -1000000;

static void note(const char *text) {
    snprintf(s_note, sizeof(s_note), "%s", text);
    s_note_until = bh_now_ms() + 3000;
}

static int load_recent(void) {
    cJSON *p = cJSON_CreateObject(), *list, *e;
    cJSON_AddNumberToObject(p, "limit", RECENT_MAX);
    list = ipc_call("storage", "history.calls_recent", p, NULL);
    s_recent_n = 0;
    cJSON_ArrayForEach(e, list) {
        const char *num = cJSON_GetStringValue(cJSON_GetObjectItem(e, "number"));
        const char *dir = cJSON_GetStringValue(cJSON_GetObjectItem(e, "direction"));
        const char *out = cJSON_GetStringValue(cJSON_GetObjectItem(e, "outcome"));
        int secs = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(e, "duration"));
        if (!num || !dir || !out || s_recent_n == RECENT_MAX) continue;
        snprintf(s_recent[s_recent_n].number, sizeof(s_recent[0].number), "%s", num);
        s_recent[s_recent_n].ts = cJSON_GetNumberValue(cJSON_GetObjectItem(e, "ts"));
        s_recent[s_recent_n].missed = !strcmp(out, "missed");
        if (!strcmp(out, "answered"))
            snprintf(s_recent[s_recent_n].right, sizeof(s_recent[0].right), "%s %d:%02d",
                     strcmp(dir, "in") ? "OUT" : "IN", secs / 60, secs % 60);
        else {   /* missed, rejected, cancelled, busy, no_answer, failed: "NO ANSWER" */
            char *r = s_recent[s_recent_n].right;
            size_t k = 0;
            for (; out[k] && k < sizeof(s_recent[0].right) - 1; k++)
                r[k] = out[k] == '_' ? ' ' : (char)toupper((unsigned char)out[k]);
            r[k] = '\0';
        }
        s_recent_n++;
    }
    int ok = list != NULL;
    cJSON_Delete(list);
    if (s_selected >= s_recent_n) s_selected = s_recent_n ? s_recent_n - 1 : 0;
    if (ok && s_seen < 0) {
        cJSON *q = cJSON_CreateObject(), *r;
        cJSON_AddStringToObject(q, "group", "phone");
        r = ipc_call("storage", "settings.get", q, NULL);
        if (r) s_seen = cJSON_GetNumberValue(cJSON_GetObjectItem(r, "calls_seen"));
        if (s_seen != s_seen) s_seen = 0;   /* NaN: never set */
        cJSON_Delete(r);
    }
    return ok ? 0 : -1;
}

/* The recent list is on screen: its missed calls aren't new any more. */
static void mark_seen(void) {
    double newest = 0;
    for (int i = 0; i < s_recent_n; i++)
        if (s_recent[i].missed && s_recent[i].ts > newest) newest = s_recent[i].ts;
    if (s_seen < 0 || newest <= s_seen) return;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "group", "phone");
    cJSON_AddStringToObject(p, "key", "calls_seen");
    cJSON_AddNumberToObject(p, "value", newest);
    cJSON *r = ipc_call("storage", "settings.set", p, NULL);
    if (r) s_seen = newest;
    cJSON_Delete(r);
    s_badge_ms = -1000000;
}

static const char *screen_phone_badge(void) {
    if (bh_now_ms() - s_badge_ms >= 2000) {
        int n = 0;
        s_badge_ms = bh_now_ms();
        s_badge[0] = '\0';
        if (load_recent() == 0 && s_seen >= 0) {
            for (int i = 0; i < s_recent_n; i++) n += s_recent[i].missed && s_recent[i].ts > s_seen;
            if (n) snprintf(s_badge, sizeof(s_badge), "%d MISSED", n);
        }
        s_recent_loaded = 0;   /* PHONE loads its own when opened */
    }
    return s_badge[0] ? s_badge : NULL;
}

/* One modem request; on failure the reason is shown for a moment. 0 or -1. */
static int act(const char *method, const char *key, const char *str, int num, const char *failed) {
    cJSON *p = NULL, *r;
    if (key) {
        p = cJSON_CreateObject();
        if (str) cJSON_AddStringToObject(p, key, str);
        else cJSON_AddNumberToObject(p, key, num);
    }
    r = ipc_call("modem", method, p, NULL);
    if (!r) note(failed);
    cJSON_Delete(r);
    phone_status_now();
    return r ? 0 : -1;
}

static int showing_call(void) { return phone_in_call() || bh_now_ms() < phone_status()->ended_until; }

/* The number E and D act on: the typed one, or the picked recent call. */
static const char *picked(void) {
    if (s_typed[0]) return s_typed;
    return s_recent_n ? s_recent[s_selected].number : NULL;
}

/* ── drawing ── */

static void header(struct ncplane *phone, int width) {
    const phone_status_t *st = phone_status();
    char right[32] = "";
    if (st->present && st->registered) {
        char bars[5] = "....";
        for (int i = 0; i < st->bars && i < 4; i++) bars[i] = '|';
        snprintf(right, sizeof(right), "%.*s %s", width - 12, st->op, bars);
    }
    ncplane_set_fg_rgb(phone, theme_text_primary());
    ncplane_set_bg_rgb(phone, theme_bg());
    ncplane_putstr_yx(phone, CONTENT_START_ROW, CONTENT_COL, "PHONE");
    ghost_text(phone, CONTENT_START_ROW, CONTENT_COL + width - bh_display_width(right),
               theme_text_muted(), right);
    const char *rule = theme_rule_glyph();
    ghost_hline(phone, CONTENT_START_ROW + 1, CONTENT_COL, width, (rule && rule[0]) ? rule : "-",
                theme_text_muted());
}

static void draw_call(struct ncplane *phone, int width, int bottom) {
    const phone_status_t *st = phone_status();
    char line[40], who[32];
    const char *name = phone_name_of(st->number);
    int64_t now = bh_now_ms();

    if (st->calls != s_call_seen) {   /* a new call: RECENT will have it after */
        s_call_seen = st->calls;
        s_tones[0] = '\0';
        s_volume = -1;
        s_recent_loaded = 0;
    }
    bh_utf8_fit(who, sizeof(who), name ? name : st->number[0] ? st->number : "UNKNOWN", width);
    ghost_text(phone, ROW_MAIN, CONTENT_COL, theme_text_primary(), who);
    if (name) ghost_text(phone, ROW_MAIN + 1, CONTENT_COL, theme_text_muted(), st->number);

    if (!phone_in_call()) {   /* just ended */
        snprintf(line, sizeof(line), "CALL ENDED  %d:%02d", st->ended_secs / 60, st->ended_secs % 60);
        ghost_text(phone, ROW_MAIN + 3, CONTENT_COL, theme_text_muted(), line);
        ghost_softkeys(phone, "", "");
        return;
    }
    if (!strcmp(st->state, "incoming") || !strcmp(st->state, "waiting")) {
        ghost_text(phone, ROW_MAIN + 3, CONTENT_COL, theme_affirm_text(), "INCOMING CALL");
        ghost_text(phone, bottom - 1, CONTENT_COL, theme_text_muted(), "A ANSWER   D REJECT");
        ghost_softkeys(phone, "", "");
        return;
    }
    if (!strcmp(st->state, "active"))
        snprintf(line, sizeof(line), "%d:%02d", st->seconds / 60, st->seconds % 60);
    else
        snprintf(line, sizeof(line), "%s", !strcmp(st->state, "held") ? "ON HOLD"
                 : !strcmp(st->state, "alerting") ? "RINGING..." : "CALLING...");
    ghost_text(phone, ROW_MAIN + 3, CONTENT_COL, theme_text_primary(), line);

    snprintf(line, sizeof(line), "%s%s", st->muted ? "MUTED  " : "", st->speaker ? "SPEAKER" : "EARPIECE");
    if (s_volume >= 0) snprintf(line + strlen(line), sizeof(line) - strlen(line), "  VOL %d", s_volume);
    ghost_text(phone, ROW_MAIN + 5, CONTENT_COL, theme_text_muted(), line);
    if (s_tones[0]) ghost_text(phone, ROW_MAIN + 6, CONTENT_COL, theme_text_muted(), s_tones);
    if (now < s_note_until) ghost_text(phone, bottom - 2, CONTENT_COL, theme_destruct_text(), s_note);
    ghost_text(phone, bottom - 1, CONTENT_COL, theme_text_muted(), "D HANG UP");
    ghost_softkeys(phone, st->muted ? "[Unmute]" : "[Mute]", st->speaker ? "[Earpiece]" : "[Speaker]");
}

static void draw_idle(struct ncplane *phone, int width, int bottom) {
    const char *why = phone_problem();
    int pin = !why && !strcmp(phone_status()->sim, "pin");
    char line[40];

    if (why) {
        ghost_text(phone, ROW_MAIN, CONTENT_COL, theme_destruct_text(), why);
    } else if (pin) {
        char stars[NUMBER_MAX + 1];
        size_t n = strlen(s_typed);
        memset(stars, '*', n);
        stars[n] = '\0';
        snprintf(line, sizeof(line), "SIM PIN: %s_", stars);
        ghost_text(phone, ROW_MAIN, CONTENT_COL, theme_text_primary(), line);
    } else if (s_typed[0]) {
        snprintf(line, sizeof(line), "%s_", s_typed);
        ghost_text(phone, ROW_MAIN, CONTENT_COL, theme_text_primary(), line);
    } else {
        ghost_text(phone, ROW_MAIN, CONTENT_COL, theme_text_muted(), "TYPE A NUMBER");
    }
    if (bh_now_ms() < s_note_until)
        ghost_text(phone, ROW_MAIN + 1, CONTENT_COL, theme_destruct_text(), s_note);

    int first = ROW_MAIN + 3, visible = bottom - first;
    if (!s_recent_n) {
        ghost_text(phone, first, CONTENT_COL, theme_text_muted(), "NO RECENT CALLS");
    } else {
        ghost_text(phone, first - 1, CONTENT_COL, theme_text_muted(), "RECENT");
        if (s_selected < s_top) s_top = s_selected;
        if (s_selected >= s_top + visible) s_top = s_selected - visible + 1;
        for (int i = s_top; i < s_recent_n && i - s_top < visible; i++) {
            char left[40];
            const char *name = phone_name_of(s_recent[i].number);
            int sel = !s_typed[0] && i == s_selected, row = first + i - s_top;
            bh_utf8_fit(left, sizeof(left), name ? name : s_recent[i].number, width - 11);
            bh_list_item(phone, row, CONTENT_COL, width, left, s_recent[i].right, sel);
            if (s_recent[i].missed && !sel)
                ghost_text(phone, row, CONTENT_COL + width - (int)strlen(s_recent[i].right),
                           theme_destruct_text(), s_recent[i].right);
        }
    }
    const char *num = pin ? NULL : picked();
    ghost_softkeys(phone, "[Back]", !num ? "" : phone_name_of(num) ? "[Message]" : "[Save]");
    if (s_asking_delete) ghost_confirm_popup(phone, "DELETE THIS CALL?", 1);
}

static void screen_phone_draw(struct ncplane *phone) {
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int bottom = (int)rows - 3, width = INNER_WIDTH(cols);

    header(phone, width);
    if (showing_call()) {
        draw_call(phone, width, bottom);
        return;
    }
    if (!s_recent_loaded) {   /* on screen now, so its missed calls are seen */
        phone_contacts_load();
        s_recent_loaded = load_recent() == 0;
        mark_seen();
    }
    draw_idle(phone, width, bottom);
}

/* ── keys ── */

static screen_id call_input(uint32_t key) {
    const phone_status_t *st = phone_status();
    int ringing = !strcmp(st->state, "incoming") || !strcmp(st->state, "waiting");
    if (!phone_in_call()) return s_self;   /* the "call ended" moment */
    if (ringing) {
        if (key == KEY_ACTION_PRIMARY || key == NCKEY_ENTER || key == '\n')
            act("call.answer", NULL, NULL, 0, "NOT ANSWERED");
        else if (key == KEY_ACTION_SECONDARY)
            act("call.hangup", NULL, NULL, 0, "NOT REJECTED");
        return s_self;
    }
    switch (key) {
    case KEY_ACTION_SECONDARY:
        act("call.hangup", NULL, NULL, 0, "HANG UP FAILED");
        break;
    case KEY_SOFT_LEFT_ACTION:
        act("call.mute", "on", NULL, !st->muted, "MUTE FAILED");
        break;
    case KEY_SOFT_RIGHT_ACTION:
        act("call.speaker", "on", NULL, !st->speaker, "SPEAKER FAILED");
        break;
    case NCKEY_UP: case NCKEY_DOWN: {
        int v = s_volume < 0 ? 3 : s_volume;
        v += key == NCKEY_UP ? 1 : -1;
        if (v < 0 || v > 5) break;
        if (act("call.volume", "level", NULL, v, "VOLUME FAILED") == 0) s_volume = v;
        break;
    }
    default:
        if (!strcmp(st->state, "active") &&
            ((key >= '0' && key <= '9') || key == '*' || key == '#')) {
            char d[2] = { (char)key, '\0' };
            size_t n = strlen(s_tones);
            act("call.dtmf", "digits", d, 0, "TONE FAILED");
            if (n == NUMBER_MAX) memmove(s_tones, s_tones + 1, n--);
            s_tones[n] = (char)key;
            s_tones[n + 1] = '\0';
        }
    }
    return s_self;
}

static screen_id screen_phone_input(uint32_t key) {
    if (showing_call()) return call_input(key);
    if (s_asking_delete) {   /* [A] YES, anything else is no */
        if (key == KEY_ACTION_PRIMARY || key == NCKEY_ENTER || key == '\n') {
            cJSON *p = cJSON_CreateObject(), *r;
            cJSON_AddStringToObject(p, "number", s_recent[s_selected].number);
            cJSON_AddNumberToObject(p, "ts", s_recent[s_selected].ts);
            r = ipc_call("storage", "history.calls_delete_entry", p, NULL);
            if (!r) note("NOT DELETED");
            cJSON_Delete(r);
            s_recent_loaded = 0;
        }
        s_asking_delete = 0;
        return s_self;
    }

    int pin = phone_status()->present && !strcmp(phone_status()->sim, "pin");
    size_t n = strlen(s_typed);
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        s_typed[0] = '\0';
        return SCREEN_HOME;
    case KEY_SOFT_RIGHT_ACTION: {
        char number[NUMBER_MAX + 1];
        if (pin || !picked()) break;
        snprintf(number, sizeof(number), "%s", picked());
        s_typed[0] = '\0';
        return phone_name_of(number) ? messages_open(number) : contacts_open_new(number);
    }
    case NCKEY_UP:
        if (s_selected > 0) s_selected--;
        break;
    case NCKEY_DOWN:
        if (s_selected < s_recent_n - 1) s_selected++;
        break;
    case KEY_ACTION_SECONDARY: case NCKEY_BACKSPACE: case 127:
        if (n) s_typed[n - 1] = '\0';
        else if (!pin && s_recent_n && key == KEY_ACTION_SECONDARY) s_asking_delete = 1;
        break;
    case KEY_ACTION_PRIMARY: case NCKEY_ENTER: case '\n':
        if (pin) {
            if (n) act("sim.unlock", "pin", s_typed, 0, "WRONG PIN");
            s_typed[0] = '\0';
        } else if (phone_problem()) {
            note(phone_problem());
        } else if (n) {
            if (act("call.dial", "number", s_typed, 0, "CALL FAILED") == 0) s_typed[0] = '\0';
        } else if (s_recent_n) {
            act("call.dial", "number", s_recent[s_selected].number, 0, "CALL FAILED");
        }
        break;
    default:
        if (n < (pin ? 8u : (size_t)NUMBER_MAX) &&
            ((key >= '0' && key <= '9') ||
             (!pin && (key == '*' || key == '#' || (key == '+' && n == 0))))) {
            s_typed[n] = (char)key;
            s_typed[n + 1] = '\0';
        }
    }
    return s_self;
}

static int screen_phone_takes_over(void) {
    phone_status();
    return showing_call();
}

static void screen_phone_on_leave(void) {
    s_typed[0] = '\0';
    s_recent_loaded = 0;
    s_asking_delete = 0;
}

static const bh_screen_t s_screen = {
    .name  = "PHONE",
    .order = 5,
    .mount = BH_MOUNT_HOME_MENU,
    .draw  = screen_phone_draw,
    .input = screen_phone_input,
    .on_leave = screen_phone_on_leave,
    .on_lock = screen_phone_on_leave,   /* a half-typed PIN or number goes */
    .prevents_autolock = screen_phone_takes_over,
    .takes_over = screen_phone_takes_over,
    .badge = screen_phone_badge,
};

__attribute__((constructor)) static void register_screen(void) {
    s_self = bh_register_screen(&s_screen);
}
