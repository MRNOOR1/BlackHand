/* Music: the folders and tracks in /data/media/music, and what plays. The
 * audio daemon plays them through the earphones.
 *   The list: W/S move, A opens a folder or plays a track, E goes to what is
 *   playing, D stops it, Q up out of a folder, then home: the music goes on.
 *   Playing: W/S the track before or after, A or E pause, D stop, Q the list. */
#include <notcurses/notcurses.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ui.h"
#include "audio.h"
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
static int s_count, s_loaded;
static int s_selected, s_top, s_outer_selected;
static int s_playing_view;               /* the track that plays, not the list */

static void load(void) {
    cJSON *p = NULL, *t;
    if (s_folder[0]) cJSON_AddStringToObject(p = cJSON_CreateObject(), "folder", s_folder);
    cJSON *r = ipc_call("audio", "music.list", p, NULL);
    s_count = 0;
    cJSON_ArrayForEach(t, r)
        if (s_count < MAX_TRACKS && cJSON_IsString(t))
            snprintf(s_tracks[s_count++], sizeof(s_tracks[0]), "%s", t->valuestring);
    s_loaded = r != NULL;
    cJSON_Delete(r);
    if (s_selected >= s_count) s_selected = s_count ? s_count - 1 : 0;
}

static int is_folder(const char *entry) {
    return entry[0] && entry[strlen(entry) - 1] == '/';
}

/* The track playing is this entry of the list shown. */
static int is_now(const audio_status_t *a, const char *entry) {
    return a->music[0] && !strcmp(entry, a->music) && !strcmp(s_folder, a->folder);
}

/* A track's name without its ".mp3"; a folder keeps its '/'. */
static void title_of(char *out, size_t size, const char *entry) {
    char name[121];
    snprintf(name, sizeof(name), "%s", entry);
    if (!is_folder(name) && strlen(name) > 4) name[strlen(name) - 4] = '\0';
    bh_sanitize(out, size, name);
}

static void right_text(struct ncplane *phone, int row, int width, const char *text) {
    ghost_text(phone, row, CONTENT_COL + width - (int)strlen(text), theme_text_muted(), text);
}

static void draw_playing(struct ncplane *phone, const audio_status_t *a, int width) {
    char title[121], line[121], where[32];
    int at = 0, tracks = 0;

    bh_header(phone, a->paused ? "PAUSED" : "NOW PLAYING");
    for (int i = 0; i < s_count; i++) {
        if (is_folder(s_tracks[i])) continue;
        tracks++;
        if (is_now(a, s_tracks[i])) at = tracks;
    }
    snprintf(where, sizeof(where), "%d OF %d", at, tracks);
    if (at) right_text(phone, CONTENT_START_ROW, width, where);

    title_of(title, sizeof(title), a->music);
    int cut = bh_utf8_fit(line, sizeof(line), title, width);
    char *space = title[cut] ? strrchr(line, ' ') : NULL;   /* two lines, broken between words */
    if (space) { cut = (int)(space - line) + 1; *space = '\0'; }
    ghost_text(phone, CONTENT_START_ROW + 3, CONTENT_COL, theme_text_primary(), line);
    bh_utf8_fit(line, sizeof(line), title + cut, width);
    ghost_text(phone, CONTENT_START_ROW + 4, CONTENT_COL, theme_text_primary(), line);
    bh_utf8_fit(line, sizeof(line), a->folder, width);
    ghost_text(phone, CONTENT_START_ROW + 5, CONTENT_COL, theme_text_muted(), line);

    audio_progress(phone, CONTENT_START_ROW + 7, width, a);

    snprintf(line, sizeof(line), "%d%%", a->volume);
    ghost_text(phone, CONTENT_START_ROW + 9, CONTENT_COL, theme_text_muted(), "VOLUME");
    audio_bar(phone, CONTENT_START_ROW + 9, CONTENT_COL + 7, width - 12, a->volume, 100);
    right_text(phone, CONTENT_START_ROW + 9, width, line);
    ghost_text(phone, CONTENT_START_ROW + 10, CONTENT_COL, theme_text_muted(), "W BACK  S NEXT  D STOP");
    ghost_softkeys(phone, "[List]", a->paused ? "[Play]" : "[Pause]");
}

static void draw_list(struct ncplane *phone, const audio_status_t *a, int bottom, int width) {
    char name[121], line[121];
    int end = a->music[0] ? bottom - 3 : a->error[0] ? bottom - 1 : bottom;

    snprintf(name, sizeof(name), "%s", s_folder[0] ? s_folder : "MUSIC");
    bh_utf8_fit(line, sizeof(line), name, width - 4);
    bh_header(phone, line);
    if (!s_count) {
        ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_muted(), "NO MUSIC");
        ghost_text(phone, LIST_ROW + 2, CONTENT_COL, theme_text_muted(), "COPY FILES TO");
        ghost_text(phone, LIST_ROW + 3, CONTENT_COL, theme_text_muted(), "/data/media/music");
    } else {
        snprintf(line, sizeof(line), "%d", s_count);
        right_text(phone, CONTENT_START_ROW, width, line);
    }
    if (s_selected < s_top) s_top = s_selected;
    if (s_selected >= s_top + end - LIST_ROW) s_top = s_selected - (end - LIST_ROW) + 1;
    for (int i = s_top; i < s_count && LIST_ROW + i - s_top < end; i++) {
        title_of(name, sizeof(name), s_tracks[i]);
        bh_list_item(phone, LIST_ROW + i - s_top, CONTENT_COL, width, name,
                     !is_now(a, s_tracks[i]) ? "" : a->paused ? "||" : "►", i == s_selected);
    }

    if (a->music[0]) {
        bh_divider(phone, bottom - 3);
        title_of(name, sizeof(name), a->music);
        bh_utf8_fit(line, sizeof(line), name, width);
        ghost_text(phone, bottom - 2, CONTENT_COL, theme_text_primary(), line);
        audio_progress(phone, bottom - 1, width, a);
    } else if (a->error[0]) {
        ghost_text(phone, bottom - 1, CONTENT_COL, theme_destruct_text(), a->error);
    }
    ghost_softkeys(phone, "[Back]", a->music[0] ? "[Playing]" : !s_count ? ""
                                    : is_folder(s_tracks[s_selected]) ? "[Open]" : "[Play]");
}

static void screen_music_draw(struct ncplane *phone) {
    const audio_status_t *a = audio_status(s_playing_view ? 250 : 1000);
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int bottom = (int)rows - 3;   /* ghost_softkeys draws its rule here */
    int width = INNER_WIDTH(cols);

    if (!a->reachable) {
        bh_header(phone, "MUSIC");
        ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_muted(), "MUSIC UNAVAILABLE");
        ghost_softkeys(phone, "[Back]", "");
        return;
    }
    if (!s_loaded) load();
    if (!a->music[0]) s_playing_view = 0;   /* it ended: the list says why */
    if (s_playing_view) draw_playing(phone, a, width);
    else draw_list(phone, a, bottom, width);
}

static screen_id playing_input(uint32_t key) {
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        s_playing_view = 0;   /* the list, on the track that plays */
        for (int i = 0; i < s_count; i++)
            if (is_now(audio_status(1000), s_tracks[i])) s_selected = i;
        break;
    case NCKEY_UP:
        audio_call("play_previous", NULL, NULL);
        break;
    case NCKEY_DOWN:
        audio_call("play_next", NULL, NULL);
        break;
    case KEY_ACTION_PRIMARY: case KEY_SOFT_RIGHT_ACTION: case NCKEY_ENTER: case '\n':
        audio_call(audio_status(1000)->paused ? "play_resume" : "play_pause", NULL, NULL);
        break;
    case KEY_ACTION_SECONDARY:
        audio_call("play_stop", NULL, NULL);
        break;
    }
    return s_self;
}

static screen_id screen_music_input(uint32_t key) {
    const audio_status_t *a = audio_status(1000);
    if (s_playing_view) return playing_input(key);
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        s_loaded = 0;   /* listed again when opened: files come by scp */
        if (!s_folder[0]) return SCREEN_HOME;
        s_folder[0] = '\0';
        s_selected = s_outer_selected;
        break;
    case NCKEY_UP:
        if (s_selected > 0) s_selected--;
        break;
    case NCKEY_DOWN:
        if (s_selected < s_count - 1) s_selected++;
        break;
    case KEY_SOFT_RIGHT_ACTION:
        if (a->music[0]) { s_playing_view = 1; break; }
        /* fall through */
    case KEY_ACTION_PRIMARY: case NCKEY_ENTER: case '\n':
        if (!s_count) break;
        if (is_folder(s_tracks[s_selected])) {
            snprintf(s_folder, sizeof(s_folder), "%.*s", (int)strlen(s_tracks[s_selected]) - 1,
                     s_tracks[s_selected]);
            s_outer_selected = s_selected;
            s_selected = s_top = 0;
            s_loaded = 0;
        } else {
            s_playing_view = is_now(a, s_tracks[s_selected]) ||
                             audio_call("music.play", s_tracks[s_selected], s_folder) == 0;
        }
        break;
    case KEY_ACTION_SECONDARY:
        audio_call("play_stop", NULL, NULL);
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
