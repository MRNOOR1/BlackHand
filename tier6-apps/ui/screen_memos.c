/* Voice memos, from the earphones' microphone. The audio daemon records and
 * plays them.
 *   E record, and E or A stop; W/S move, A play (or pause/resume the one
 *   playing), D deletes (asks first), Q home: recording stops and is kept. */
#include <notcurses/notcurses.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "ui.h"
#include "audio.h"
#include "bh_skin.h"
#include "config.h"
#include "draw_utils.h"
#include "ipc.h"
#include "services/theme_service.h"

/* This screen's id, given when it registers with the UI below. */
static screen_id s_self;

#define MAX_MEMOS 100   /* as many as the daemon lists */
#define LIST_ROW (CONTENT_START_ROW + 2)
#define WAVE_COLS 26
#define WAVE_ROWS 4

typedef struct {
    char name[32];      /* 2026-12-12_14-05-33.wav */
    int secs;
} memo;

static memo s_memos[MAX_MEMOS];
static int s_count, s_loaded, s_selected, s_top, s_asking_delete;
static int s_recording, s_no_microphone;
static unsigned char s_wave[WAVE_COLS];   /* the last sounds, in half rows; 0: none yet */
static int s_wave_ms;

static void load(void) {
    cJSON *list = ipc_call("audio", "memo.list", NULL, NULL), *m;
    s_count = 0;
    cJSON_ArrayForEach(m, list) {
        const char *n = cJSON_GetStringValue(cJSON_GetObjectItem(m, "name"));
        cJSON *secs = cJSON_GetObjectItem(m, "secs");
        if (!n || s_count == MAX_MEMOS) continue;
        snprintf(s_memos[s_count].name, sizeof(s_memos[0].name), "%s", n);
        s_memos[s_count++].secs = cJSON_IsNumber(secs) ? secs->valueint : 0;
    }
    s_loaded = list != NULL;
    cJSON_Delete(list);
    if (s_selected >= s_count) s_selected = s_count ? s_count - 1 : 0;
}

/* "TODAY 14:05", "YESTERDAY 14:05" or "12 DEC 14:05" from 2026-12-12_14-05-33.wav. */
static void when(char *out, size_t size, const char *name) {
    static const char *const MONTHS[] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                          "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };
    int y, mo, d, h, mi;
    if (sscanf(name, "%d-%d-%d_%d-%d", &y, &mo, &d, &h, &mi) != 5 || mo < 1 || mo > 12) {
        snprintf(out, size, "%.12s", name);
        return;
    }
    for (int ago = 0; ago < 2; ago++) {
        time_t now = time(NULL);
        struct tm t;
        localtime_r(&now, &t);
        t.tm_mday -= ago;
        t.tm_hour = 12;   /* a day is 23 or 25 hours long twice a year */
        mktime(&t);
        if (t.tm_year + 1900 == y && t.tm_mon + 1 == mo && t.tm_mday == d) {
            snprintf(out, size, "%s %02d:%02d", ago ? "YESTERDAY" : "TODAY", h, mi);
            return;
        }
    }
    snprintf(out, size, "%d %s %02d:%02d", d, MONTHS[mo - 1], h, mi);
}

/* A sound in half rows, 1 to 8: each step up is 1.4 times as loud. */
static int height(int level) {
    int h = 2 * WAVE_ROWS;
    for (int least = 50; h > 1 && level < least; least = least * 7 / 10) h--;
    return h;
}

static void draw_recording(struct ncplane *phone, const audio_status_t *a, int width) {
    char line[16];
    if (a->record_ms != s_wave_ms) {
        s_wave_ms = a->record_ms;
        memmove(s_wave, s_wave + 1, WAVE_COLS - 1);
        s_wave[WAVE_COLS - 1] = (unsigned char)height(a->level);
    }
    bh_header(phone, "RECORDING");
    if (a->record_ms / 1000 % 2 == 0)
        ghost_text(phone, CONTENT_START_ROW, CONTENT_COL + width - 1, theme_destruct_text(), "•");
    snprintf(line, sizeof(line), "%d:%02d", a->record_ms / 60000, a->record_ms / 1000 % 60);
    ghost_text(phone, CONTENT_START_ROW + 3, CONTENT_COL + (width - (int)strlen(line)) / 2,
               theme_text_primary(), line);
    for (int c = 0; c < WAVE_COLS && c < width; c++)
        for (int up = 0; up < WAVE_ROWS; up++) {
            int half = s_wave[c] - 2 * up;
            if (half > 0)
                ghost_text(phone, CONTENT_START_ROW + 8 - up, CONTENT_COL + c, theme_destruct_text(),
                           half > 1 ? "█" : "▄");
        }
    ghost_softkeys(phone, "[Back]", "[Stop]");
}

static void draw_list(struct ncplane *phone, const audio_status_t *a, int bottom, int width) {
    const char *note = s_no_microphone ? "NO MICROPHONE" : a->record_error ? "RECORDING CUT SHORT" : a->error;
    int end = a->memo[0] ? bottom - 2 : note[0] ? bottom - 1 : bottom;
    char left[24], right[32];

    bh_header(phone, "MEMOS");
    if (!s_count) {
        ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_muted(), "NO MEMOS");
        ghost_text(phone, LIST_ROW + 2, CONTENT_COL, theme_text_muted(), "E TO RECORD");
    } else {
        snprintf(right, sizeof(right), "%d", s_count);
        ghost_text(phone, CONTENT_START_ROW, CONTENT_COL + width - (int)strlen(right), theme_text_muted(), right);
    }
    if (s_selected < s_top) s_top = s_selected;
    if (s_selected >= s_top + end - LIST_ROW) s_top = s_selected - (end - LIST_ROW) + 1;
    for (int i = s_top; i < s_count && LIST_ROW + i - s_top < end; i++) {
        const char *mark = strcmp(s_memos[i].name, a->memo) ? "" : a->paused ? "|| " : "► ";
        when(left, sizeof(left), s_memos[i].name);
        snprintf(right, sizeof(right), "%s%d:%02d", mark, s_memos[i].secs / 60, s_memos[i].secs % 60);
        bh_list_item(phone, LIST_ROW + i - s_top, CONTENT_COL, width, left, right, i == s_selected);
    }
    if (a->memo[0]) {
        bh_divider(phone, bottom - 2);
        audio_progress(phone, bottom - 1, width, a);
    } else if (note[0]) {
        ghost_text(phone, bottom - 1, CONTENT_COL, theme_destruct_text(), note);
    }
    ghost_softkeys(phone, "[Back]", "[Record]");
}

static void screen_memos_draw(struct ncplane *phone) {
    const audio_status_t *a = audio_status(s_recording ? 200 : 1000);
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int bottom = (int)rows - 3;   /* ghost_softkeys draws its rule here */
    int width = INNER_WIDTH(cols);

    if (s_recording && !a->recording) s_loaded = 0;   /* it ended: list the new memo */
    s_recording = a->recording;
    if (!a->reachable) {
        bh_header(phone, "MEMOS");
        ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_muted(), "MEMOS UNAVAILABLE");
        ghost_softkeys(phone, "[Back]", "");
        return;
    }
    if (a->recording) { draw_recording(phone, a, width); return; }
    if (!s_loaded) load();
    draw_list(phone, a, bottom, width);
    if (s_asking_delete) ghost_confirm_popup(phone, "DELETE MEMO?", 1);
}

static screen_id screen_memos_input(uint32_t key) {
    const audio_status_t *a = audio_status(1000);
    int accept = key == KEY_ACTION_PRIMARY || key == NCKEY_ENTER || key == '\n';

    if (s_asking_delete) {   /* [A] YES, anything else is no */
        if (accept || key == KEY_SOFT_RIGHT_ACTION) audio_call("memo.delete", s_memos[s_selected].name, NULL);
        s_asking_delete = 0;
        s_loaded = 0;
        return s_self;
    }
    if (a->recording) {
        if (accept || key == KEY_SOFT_RIGHT_ACTION || key == KEY_SOFT_LEFT_ACTION) {
            audio_call("record_stop", NULL, NULL);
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
    case KEY_SOFT_RIGHT_ACTION:
        memset(s_wave, 0, sizeof(s_wave));
        s_no_microphone = audio_call("memo.record", NULL, NULL) != 0 && a->reachable;
        s_selected = 0;   /* the new memo will be first */
        break;
    case KEY_ACTION_PRIMARY: case NCKEY_ENTER: case '\n':
        if (!s_count) break;
        s_no_microphone = 0;
        if (!strcmp(s_memos[s_selected].name, a->memo))
            audio_call(a->paused ? "play_resume" : "play_pause", NULL, NULL);
        else
            audio_call("memo.play", s_memos[s_selected].name, NULL);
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
