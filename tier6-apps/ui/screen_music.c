/* Music: the folders and tracks in /data/media/music, and what plays. The
 * audio daemon plays them through the earphones; the screen asks it once a
 * second.
 *   W/S move, A or E open a folder or play (or pause/resume the one playing),
 *   D stop, Back up out of a folder, then home: the music goes on. */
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

#define MAX_TRACKS 150   /* as many as the daemon lists */
#define LIST_ROW (CONTENT_START_ROW + 2)

static char s_tracks[MAX_TRACKS][121];   /* a folder ends in '/' */
static char s_folder[121];               /* the folder open, "" for the top */
static int s_count, s_loaded, s_reachable;
static int s_selected, s_top, s_outer_selected;
static int s_playing, s_paused, s_elapsed_ms, s_volume;
static char s_now[121], s_now_folder[121], s_error[32];   /* what plays, why it stopped */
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
        cJSON *p = NULL, *t;
        if (s_folder[0]) cJSON_AddStringToObject(p = cJSON_CreateObject(), "folder", s_folder);
        cJSON *r = ipc_call("audio", "music.list", p, NULL);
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
    copy(s_now_folder, sizeof(s_now_folder), cJSON_GetObjectItem(r, "folder"));
    copy(s_error, sizeof(s_error), cJSON_GetObjectItem(r, "error"));
    cJSON_Delete(r);
    s_last_poll_ms = now_ms();
}

static int is_folder(const char *entry) {
    return entry[0] && entry[strlen(entry) - 1] == '/';
}

/* The track playing is this entry of the list shown. */
static int is_now(const char *entry) {
    return s_now[0] && !strcmp(entry, s_now) && !strcmp(s_folder, s_now_folder);
}

/* A track's name without its extension (a folder keeps its '/'), cut to
   `max` UTF-8 characters. */
static void fit(char *out, size_t size, const char *s, int max) {
    size_t end = strlen(s) > 4 && !is_folder(s) ? strlen(s) - 4 : strlen(s), i = 0;
    int chars = 0;
    while (i < end && i + 1 < size) {
        if (((unsigned char)s[i] & 0xC0) != 0x80 && chars++ == max) break;
        i++;
    }
    memcpy(out, s, i);
    out[i] = '\0';
}

static void screen_music_draw(struct ncplane *phone) {
    if (now_ms() - s_last_poll_ms >= 1000) poll_daemon();
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int bottom = (int)rows - 3;   /* ghost_softkeys draws its rule here */
    int width = INNER_WIDTH(cols);

    ncplane_set_fg_rgb(phone, theme_text_primary());
    ncplane_set_bg_rgb(phone, theme_bg());
    char folder[122], title[122];
    snprintf(folder, sizeof(folder), "%s/", s_folder);   /* the '/' keeps fit off the end */
    fit(title, sizeof(title), folder, width);
    ncplane_putstr_yx(phone, CONTENT_START_ROW, CONTENT_COL, s_folder[0] ? title : "MUSIC");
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
        const char *mark = !is_now(s_tracks[i]) ? "" : s_paused ? "||" : ">>";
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
    ghost_softkeys(phone, "[Back]", is_folder(s_tracks[s_selected]) ? "[Open]"
                                    : is_now(s_tracks[s_selected]) ? (s_paused ? "[Play]" : "[Pause]")
                                    : "[Play]");
}

static screen_id screen_music_input(uint32_t key) {
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        s_loaded = 0;   /* listed again when opened: files come by scp */
        if (s_folder[0]) {
            s_folder[0] = '\0';
            s_selected = s_outer_selected;
            s_last_poll_ms = -1000000;
            break;
        }
        return SCREEN_HOME;
    case NCKEY_UP:
        if (s_selected > 0) s_selected--;
        break;
    case NCKEY_DOWN:
        if (s_selected < s_count - 1) s_selected++;
        break;
    case KEY_ACTION_PRIMARY: case KEY_SOFT_RIGHT_ACTION: case NCKEY_ENTER: case '\n':
        if (!s_count) break;
        if (is_folder(s_tracks[s_selected])) {
            snprintf(s_folder, sizeof(s_folder), "%.*s", (int)strlen(s_tracks[s_selected]) - 1,
                     s_tracks[s_selected]);
            s_outer_selected = s_selected;
            s_selected = s_top = 0;
            s_loaded = 0;
        } else if (is_now(s_tracks[s_selected])) {
            cJSON_Delete(ipc_call("audio", s_paused ? "play_resume" : "play_pause", NULL, NULL));
        } else {
            cJSON *p = cJSON_CreateObject();
            cJSON_AddStringToObject(p, "name", s_tracks[s_selected]);
            if (s_folder[0]) cJSON_AddStringToObject(p, "folder", s_folder);
            cJSON_Delete(ipc_call("audio", "music.play", p, NULL));
        }
        s_last_poll_ms = -1000000;
        break;
    case KEY_ACTION_SECONDARY:
        cJSON_Delete(ipc_call("audio", "play_stop", NULL, NULL));
        s_last_poll_ms = -1000000;
        break;
    }
    return s_self;
}

static const bh_screen_t s_screen = {
    .name  = "MUSIC",
    .order = 50,
    .mount = BH_MOUNT_HOME_MENU,
    .draw  = screen_music_draw,
    .input = screen_music_input,
};

__attribute__((constructor)) static void register_screen(void) {
    s_self = bh_register_screen(&s_screen);
}
