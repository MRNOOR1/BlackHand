/* Voice memos, from the earphones' microphone. The audio daemon records and
 * plays them; the screen asks it once a second.
 *   E record, and E or A stop; W/S move, A play (or pause/resume the one
 *   playing), D deletes (asks first), Q home: recording stops and is kept. */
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

#define MAX_MEMOS 100   /* as many as the daemon lists */
#define LIST_ROW (CONTENT_START_ROW + 2)

typedef struct {
    char name[32];      /* 2026-12-12_14-05-33.wav */
    int secs;
} memo;

static memo s_memos[MAX_MEMOS];
static int s_count, s_loaded, s_reachable;
static int s_selected, s_top, s_asking_delete;
static int s_playing, s_paused, s_recording, s_elapsed_ms, s_record_ms;
static int s_no_microphone, s_record_error;
static char s_now[32], s_error[32];   /* the memo playing, why playing stopped */
static long s_last_poll_ms = -1000000;

static long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static void poll_daemon(void) {
    cJSON *r = ipc_call("audio", "status", NULL, NULL);
    int was_recording = s_recording;
    s_reachable = r != NULL;
    s_playing = cJSON_IsTrue(cJSON_GetObjectItem(r, "playing"));
    s_paused = cJSON_IsTrue(cJSON_GetObjectItem(r, "paused"));
    s_recording = cJSON_IsTrue(cJSON_GetObjectItem(r, "recording"));
    s_record_error = cJSON_IsTrue(cJSON_GetObjectItem(r, "record_error"));
    s_elapsed_ms = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(r, "elapsed_ms"));
    s_record_ms = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(r, "record_ms"));
    const char *dir = cJSON_GetStringValue(cJSON_GetObjectItem(r, "dir"));
    const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(r, "name"));
    const char *error = cJSON_GetStringValue(cJSON_GetObjectItem(r, "error"));
    snprintf(s_now, sizeof(s_now), "%s", dir && name && !strcmp(dir, "memos") ? name : "");
    snprintf(s_error, sizeof(s_error), "%s", error ? error : "");
    cJSON_Delete(r);
    if (was_recording && !s_recording) s_loaded = 0;   /* it ended: list the new memo */

    if (!s_loaded && s_reachable) {
        cJSON *list = ipc_call("audio", "memo.list", NULL, NULL), *m;
        s_count = 0;
        cJSON_ArrayForEach(m, list) {
            const char *n = cJSON_GetStringValue(cJSON_GetObjectItem(m, "name"));
            if (!n || s_count == MAX_MEMOS) continue;
            snprintf(s_memos[s_count].name, sizeof(s_memos[0].name), "%s", n);
            s_memos[s_count++].secs = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(m, "secs"));
        }
        s_loaded = list != NULL;
        cJSON_Delete(list);
        if (s_selected >= s_count) s_selected = s_count ? s_count - 1 : 0;
    }
    s_last_poll_ms = now_ms();
}

/* "12 DEC 14:05" from 2026-12-12_14-05-33.wav. */
static void when(char *out, size_t size, const char *name) {
    static const char *const MONTHS[] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                          "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };
    int y, mo, d, h, mi;
    if (sscanf(name, "%d-%d-%d_%d-%d", &y, &mo, &d, &h, &mi) == 5 && mo >= 1 && mo <= 12)
        snprintf(out, size, "%02d %s %02d:%02d", d, MONTHS[mo - 1], h, mi);
    else
        snprintf(out, size, "%.12s", name);
}

static void draw_list(struct ncplane *phone, int bottom, int width) {
    if (!s_count) {
        ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_muted(), "NO MEMOS");
        ghost_text(phone, LIST_ROW + 2, CONTENT_COL, theme_text_muted(), "E TO RECORD");
        return;
    }
    int visible = bottom - 1 - LIST_ROW;   /* the last line says what plays */
    if (s_selected < s_top) s_top = s_selected;
    if (s_selected >= s_top + visible) s_top = s_selected - visible + 1;
    for (int i = s_top; i < s_count && LIST_ROW + i - s_top < bottom - 1; i++) {
        char left[24], right[32];
        const char *mark = strcmp(s_memos[i].name, s_now) ? "" : s_paused ? "|| " : ">> ";
        when(left, sizeof(left), s_memos[i].name);
        snprintf(right, sizeof(right), "%s%d:%02d", mark, s_memos[i].secs / 60, s_memos[i].secs % 60);
        bh_list_item(phone, LIST_ROW + i - s_top, CONTENT_COL, width, left, right, i == s_selected);
    }
}

static void screen_memos_draw(struct ncplane *phone) {
    if (now_ms() - s_last_poll_ms >= 1000) poll_daemon();
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int bottom = (int)rows - 3;   /* ghost_softkeys draws its rule here */
    int width = INNER_WIDTH(cols);

    ncplane_set_fg_rgb(phone, theme_text_primary());
    ncplane_set_bg_rgb(phone, theme_bg());
    ncplane_putstr_yx(phone, CONTENT_START_ROW, CONTENT_COL, "MEMOS");
    const char *rule = theme_rule_glyph();
    ghost_hline(phone, CONTENT_START_ROW + 1, CONTENT_COL, width, (rule && rule[0]) ? rule : "-",
                theme_text_muted());

    if (!s_reachable) {
        ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_muted(), "MEMOS UNAVAILABLE");
        ghost_softkeys(phone, "[Back]", "");
        return;
    }
    if (s_recording) {
        char line[32];
        snprintf(line, sizeof(line), "RECORDING  %d:%02d", s_record_ms / 60000, s_record_ms / 1000 % 60);
        ghost_text(phone, LIST_ROW, CONTENT_COL, theme_destruct_text(), line);
        ghost_softkeys(phone, "[Back]", "[Stop]");
        return;
    }
    draw_list(phone, bottom, width);

    char line[40] = "";
    if (s_no_microphone) snprintf(line, sizeof(line), "NO MICROPHONE");
    else if (s_record_error) snprintf(line, sizeof(line), "RECORDING CUT SHORT");
    else if (s_now[0]) snprintf(line, sizeof(line), "%d:%02d", s_elapsed_ms / 60000, s_elapsed_ms / 1000 % 60);
    else snprintf(line, sizeof(line), "%s", s_error);
    ghost_text(phone, bottom - 1, CONTENT_COL, s_now[0] ? theme_text_muted() : theme_destruct_text(), line);
    ghost_softkeys(phone, "[Back]", "[Record]");
    if (s_asking_delete) ghost_confirm_popup(phone, "DELETE MEMO?", 1);
}

static void call(const char *method, const char *name) {
    cJSON *p = NULL;
    if (name) {
        p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "name", name);
    }
    cJSON_Delete(ipc_call("audio", method, p, NULL));
    s_last_poll_ms = -1000000;
}

static screen_id screen_memos_input(uint32_t key) {
    int accept = key == KEY_ACTION_PRIMARY || key == NCKEY_ENTER || key == '\n';

    if (s_asking_delete) {   /* [A] YES, anything else is no */
        if (accept || key == KEY_SOFT_RIGHT_ACTION) call("memo.delete", s_memos[s_selected].name);
        s_asking_delete = 0;
        s_loaded = 0;
        return s_self;
    }
    if (s_recording) {
        if (accept || key == KEY_SOFT_RIGHT_ACTION || key == KEY_SOFT_LEFT_ACTION) {
            call("record_stop", NULL);
            s_loaded = 0;
        }
        return key == KEY_SOFT_LEFT_ACTION ? SCREEN_HOME : s_self;
    }
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        return SCREEN_HOME;
    case NCKEY_UP:
        if (s_selected > 0) s_selected--;
        break;
    case NCKEY_DOWN:
        if (s_selected < s_count - 1) s_selected++;
        break;
    case KEY_SOFT_RIGHT_ACTION: {
        cJSON *r = ipc_call("audio", "memo.record", NULL, NULL);
        s_no_microphone = r == NULL && s_reachable;
        cJSON_Delete(r);
        s_selected = 0;   /* the new memo will be first */
        s_last_poll_ms = -1000000;
        break;
    }
    case KEY_ACTION_PRIMARY: case NCKEY_ENTER: case '\n':
        if (!s_count) break;
        s_no_microphone = 0;
        if (!strcmp(s_memos[s_selected].name, s_now))
            call(s_paused ? "play_resume" : "play_pause", NULL);
        else
            call("memo.play", s_memos[s_selected].name);
        break;
    case KEY_ACTION_SECONDARY:
        s_asking_delete = s_count > 0;
        break;
    }
    return s_self;
}

static const bh_screen_t s_screen = {
    .name  = "MEMOS",
    .order = 60,
    .mount = BH_MOUNT_HOME_MENU,
    .draw  = screen_memos_draw,
    .input = screen_memos_input,
};

__attribute__((constructor)) static void register_screen(void) {
    s_self = bh_register_screen(&s_screen);
}
