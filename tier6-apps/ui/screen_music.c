/* Music: the tracks in /data/media/music, and what plays. The audio daemon
 * plays them through the earphones; the screen asks it once a second.
 *   W/S move, A or E play (or pause/resume the one playing), D stop, Q home:
 *   the music goes on. */
#include <notcurses/notcurses.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "apps.h"
#include "bh_skin.h"
#include "config.h"
#include "draw_utils.h"
#include "ipc.h"
#include "services/theme_service.h"

#define MAX_TRACKS 150   /* as many as the daemon lists */
#define LIST_ROW (CONTENT_START_ROW + 2)

static char s_tracks[MAX_TRACKS][121];
static int s_count, s_loaded, s_reachable;
static int s_selected, s_top;
static int s_playing, s_paused, s_elapsed_ms, s_volume;
static char s_now[121], s_error[32];   /* the music track playing, why it stopped */
static long s_last_poll_ms = -1000000;

static long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static void copy(char *out, size_t size, cJSON *s) {
    snprintf(out, size, "%s", cJSON_IsString(s) ? s->valuestring : "");
}

static void poll_daemon(void) {
    if (!s_loaded) {
        cJSON *r = ipc_call("audio", "music.list", NULL, NULL), *t;
        s_count = 0;
        cJSON_ArrayForEach(t, r)
            if (s_count < MAX_TRACKS) copy(s_tracks[s_count++], sizeof(s_tracks[0]), t);
        s_loaded = r != NULL;
        cJSON_Delete(r);
        if (s_selected >= s_count) s_selected = s_count ? s_count - 1 : 0;
    }
    cJSON *r = ipc_call("audio", "status", NULL, NULL);
    s_reachable = r != NULL;
    s_playing = cJSON_IsTrue(cJSON_GetObjectItem(r, "playing"));
    s_paused = cJSON_IsTrue(cJSON_GetObjectItem(r, "paused"));
    s_elapsed_ms = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(r, "elapsed_ms"));
    s_volume = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(r, "volume"));
    const char *dir = cJSON_GetStringValue(cJSON_GetObjectItem(r, "dir"));
    copy(s_now, sizeof(s_now), dir && !strcmp(dir, "music") ? cJSON_GetObjectItem(r, "name") : NULL);
    copy(s_error, sizeof(s_error), cJSON_GetObjectItem(r, "error"));
    cJSON_Delete(r);
    s_last_poll_ms = now_ms();
}

/* A name without its extension, cut to `max` UTF-8 characters. */
static void fit(char *out, size_t size, const char *s, int max) {
    size_t end = strlen(s) > 4 ? strlen(s) - 4 : strlen(s), i = 0;
    int chars = 0;
    while (i < end && i + 1 < size) {
        if (((unsigned char)s[i] & 0xC0) != 0x80 && chars++ == max) break;
        i++;
    }
    memcpy(out, s, i);
    out[i] = '\0';
}

void screen_music_draw(struct ncplane *phone) {
    if (now_ms() - s_last_poll_ms >= 1000) poll_daemon();
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int bottom = (int)rows - 3;   /* ghost_softkeys draws its rule here */
    int width = INNER_WIDTH(cols);

    ncplane_set_fg_rgb(phone, theme_text_primary());
    ncplane_set_bg_rgb(phone, theme_bg());
    ncplane_putstr_yx(phone, CONTENT_START_ROW, CONTENT_COL, "MUSIC");
    const char *rule = theme_rule_glyph();
    ghost_hline(phone, CONTENT_START_ROW + 1, CONTENT_COL, width, (rule && rule[0]) ? rule : "-",
                theme_text_muted());

    if (!s_reachable) {
        ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_muted(), "MUSIC UNAVAILABLE");
        ghost_softkeys(phone, "[Back]", "");
        return;
    }
    if (!s_count) {
        ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_muted(), "NO MUSIC");
        ghost_text(phone, LIST_ROW + 2, CONTENT_COL, theme_text_muted(), "COPY FILES TO");
        ghost_text(phone, LIST_ROW + 3, CONTENT_COL, theme_text_muted(), "/data/media/music");
        ghost_softkeys(phone, "[Back]", "");
        return;
    }

    int visible = bottom - 1 - LIST_ROW;   /* the last line says what plays */
    if (s_selected < s_top) s_top = s_selected;
    if (s_selected >= s_top + visible) s_top = s_selected - visible + 1;
    for (int i = s_top; i < s_count && LIST_ROW + i - s_top < bottom - 1; i++) {
        const char *mark = strcmp(s_tracks[i], s_now) ? "" : s_paused ? "||" : ">>";
        char name[121];
        fit(name, sizeof(name), s_tracks[i], width - 6);
        bh_list_item(phone, LIST_ROW + i - s_top, CONTENT_COL, width, name, mark, i == s_selected);
    }

    char line[40];
    if (s_now[0])
        snprintf(line, sizeof(line), "%d:%02d   VOL %d", s_elapsed_ms / 60000, s_elapsed_ms / 1000 % 60, s_volume);
    else
        snprintf(line, sizeof(line), "%s", s_error);
    ghost_text(phone, bottom - 1, CONTENT_COL, s_now[0] ? theme_text_muted() : theme_destruct_text(), line);
    ghost_softkeys(phone, "[Back]", s_now[0] && !strcmp(s_tracks[s_selected], s_now)
                                       ? (s_paused ? "[Play]" : "[Pause]") : "[Play]");
}

screen_id screen_music_input(uint32_t key) {
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        s_loaded = 0;   /* listed again when opened: files come by scp */
        return SCREEN_HOME;
    case NCKEY_UP:
        if (s_selected > 0) s_selected--;
        break;
    case NCKEY_DOWN:
        if (s_selected < s_count - 1) s_selected++;
        break;
    case KEY_ACTION_PRIMARY: case KEY_SOFT_RIGHT_ACTION: case NCKEY_ENTER: case '\n':
        if (!s_count) break;
        if (s_now[0] && !strcmp(s_tracks[s_selected], s_now)) {
            cJSON_Delete(ipc_call("audio", s_paused ? "play_resume" : "play_pause", NULL, NULL));
        } else {
            cJSON *p = cJSON_CreateObject();
            cJSON_AddStringToObject(p, "name", s_tracks[s_selected]);
            cJSON_Delete(ipc_call("audio", "music.play", p, NULL));
        }
        s_last_poll_ms = -1000000;
        break;
    case KEY_ACTION_SECONDARY:
        cJSON_Delete(ipc_call("audio", "play_stop", NULL, NULL));
        s_last_poll_ms = -1000000;
        break;
    }
    return SCREEN_MUSIC;
}
