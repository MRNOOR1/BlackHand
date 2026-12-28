/* Notes: NEW NOTE, then the notes, last edited first. Storage keeps them.
 *   List:   W/S move, A or E open, D deletes (asks first), Q home.
 *   Editor: digits type (multitap), A new line, D backspace, E or # case,
 *           Q saves and goes back. A note left empty is deleted. */
#include <notcurses/notcurses.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "ui.h"
#include "bh_skin.h"
#include "config.h"
#include "draw_utils.h"
#include "ipc.h"
#include "services/multitap_service.h"
#include "services/theme_service.h"

/* This screen's id, given when it registers with the UI below. */
static screen_id s_self;

#define MAX_NOTES 100      /* as many as storage keeps */
#define TEXT_MAX  2000     /* storage's limit, in bytes */
#define LIST_ROW  (CONTENT_START_ROW + 2)

typedef struct {
    double id;
    long ts;
    char title[41];
} note;

static note s_notes[MAX_NOTES];
static int s_count, s_loaded, s_reachable;
static int s_selected;             /* 0 is NEW NOTE, n is s_notes[n - 1] */
static int s_top;
static int s_asking_delete;

static int s_editing;
static double s_edit_id;           /* -1 while it is a new note */
static char s_text[TEXT_MAX + 1];
static int s_save_failed;
static multitap_state s_mt;

static void load_list(void) {
    cJSON *r = ipc_call("storage", "notes.list", NULL, NULL);
    s_reachable = r != NULL;
    s_count = 0;
    cJSON *n;
    cJSON_ArrayForEach(n, r) {
        const char *title = cJSON_GetStringValue(cJSON_GetObjectItem(n, "title"));
        if (s_count == MAX_NOTES || !title) continue;
        note *x = &s_notes[s_count++];
        x->id = cJSON_GetNumberValue(cJSON_GetObjectItem(n, "id"));
        x->ts = (long)cJSON_GetNumberValue(cJSON_GetObjectItem(n, "ts"));
        snprintf(x->title, sizeof(x->title), "%s", title[0] ? title : "(blank line)");
    }
    cJSON_Delete(r);
    if (s_selected > s_count) s_selected = s_count;
    s_loaded = s_reachable;   /* storage down: ask again next frame */
}

static cJSON *id_param(double id) {
    cJSON *p = cJSON_CreateObject();
    cJSON_AddNumberToObject(p, "id", id);
    return p;
}

static void open_note(void) {
    s_text[0] = '\0';
    s_edit_id = -1;
    if (s_selected > 0) {
        s_edit_id = s_notes[s_selected - 1].id;
        cJSON *r = ipc_call("storage", "notes.get", id_param(s_edit_id), NULL);
        const char *text = cJSON_GetStringValue(cJSON_GetObjectItem(r, "text"));
        if (!text) {           /* gone or unreadable: never open it as empty */
            cJSON_Delete(r);
            s_loaded = 0;
            return;
        }
        snprintf(s_text, sizeof(s_text), "%s", text);
        cJSON_Delete(r);
    }
    multitap_init(&s_mt);
    s_save_failed = 0;
    s_editing = 1;
}

/* 0 when the note is safe in storage, or there was nothing to keep. */
static int save_note(void) {
    cJSON *r;
    if (!s_text[0]) {
        if (s_edit_id < 0) return 0;
        r = ipc_call("storage", "notes.delete", id_param(s_edit_id), NULL);
    } else {
        cJSON *p = s_edit_id < 0 ? cJSON_CreateObject() : id_param(s_edit_id);
        cJSON_AddStringToObject(p, "text", s_text);
        r = ipc_call("storage", "notes.save", p, NULL);
    }
    int ok = r != NULL;
    cJSON_Delete(r);
    return ok ? 0 : -1;
}

/* Bytes in the first `max` characters of UTF-8 `s` (or up to a newline):
 * the keypad types ASCII, but a note may hold anything. */
static int fit(const char *s, int max) {
    int len = 0, chars = 0;
    while (s[len] && s[len] != '\n') {
        if (((unsigned char)s[len] & 0xC0) != 0x80 && chars++ == max) break;
        len++;
    }
    return len;
}

/* "14:05" today, "12 DEC" before. */
static void when(char *out, size_t size, long ts) {
    time_t now = time(NULL), t = ts;
    struct tm a, b;
    localtime_r(&now, &a);
    localtime_r(&t, &b);
    if (a.tm_year == b.tm_year && a.tm_yday == b.tm_yday) strftime(out, size, "%H:%M", &b);
    else strftime(out, size, "%d %b", &b);
    for (char *c = out; *c; c++) *c = (char)toupper((unsigned char)*c);
}

static void draw_list(struct ncplane *phone, int bottom, int width) {
    if (!s_loaded) load_list();
    if (!s_reachable) {
        ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_muted(), "NOTES UNAVAILABLE");
        ghost_softkeys(phone, "[Back]", "");
        return;
    }
    int visible = bottom - LIST_ROW;
    if (s_selected < s_top) s_top = s_selected;
    if (s_selected >= s_top + visible) s_top = s_selected - visible + 1;
    for (int i = s_top; i <= s_count && LIST_ROW + i - s_top < bottom; i++) {
        char date[16] = "", title[41];
        if (i == 0) {
            snprintf(title, sizeof(title), "NEW NOTE");
            if (s_count == MAX_NOTES) snprintf(date, sizeof(date), "FULL");
        } else {
            when(date, sizeof(date), s_notes[i - 1].ts);
            const char *t = s_notes[i - 1].title;
            snprintf(title, sizeof(title), "%.*s", fit(t, width - 3 - (int)strlen(date)), t);
        }
        bh_list_item(phone, LIST_ROW + i - s_top, CONTENT_COL, width, title, date, i == s_selected);
    }
    ghost_softkeys(phone, "[Back]", "[Open]");
    if (s_asking_delete) ghost_confirm_popup(phone, "DELETE NOTE?", 1);
}

/* The text wrapped to the width, the end (where typing goes) kept in view. */
static void draw_editor(struct ncplane *phone, int bottom, int width) {
    int starts[TEXT_MAX + 2], lens[TEXT_MAX + 2], n = 0;
    char shown[TEXT_MAX + 2];
    snprintf(shown, sizeof(shown), "%s_", s_text);
    for (int i = 0; ; ) {
        int len = fit(shown + i, width);
        starts[n] = i;
        lens[n++] = len;
        i += len;
        if (shown[i] == '\n') i++;
        else if (!shown[i]) break;
    }
    int first = n - (bottom - LIST_ROW);
    if (first < 0) first = 0;
    ncplane_set_fg_rgb(phone, theme_text_primary());
    for (int l = first; l < n; l++)
        ncplane_printf_yx(phone, LIST_ROW + l - first, CONTENT_COL, "%.*s", lens[l], shown + starts[l]);
    if (s_save_failed)
        ghost_text(phone, bottom - 1, CONTENT_COL, theme_destruct_text(), "NOT SAVED");
    ghost_softkeys(phone, "[Save]", s_mt.uppercase ? "[ABC]" : "[abc]");
}

static void screen_notes_draw(struct ncplane *phone) {
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int bottom = (int)rows - 3;   /* ghost_softkeys draws its rule here */
    int width = INNER_WIDTH(cols);

    ncplane_set_fg_rgb(phone, theme_text_primary());
    ncplane_set_bg_rgb(phone, theme_bg());
    ncplane_putstr_yx(phone, CONTENT_START_ROW, CONTENT_COL, "NOTES");
    const char *rule = theme_rule_glyph();
    ghost_hline(phone, CONTENT_START_ROW + 1, CONTENT_COL, width, (rule && rule[0]) ? rule : "-",
                theme_text_muted());
    if (s_editing) draw_editor(phone, bottom, width);
    else draw_list(phone, bottom, width);
}

static void type_char(char c) {
    size_t len = strlen(s_text);
    if (len < TEXT_MAX) {
        s_text[len] = c;
        s_text[len + 1] = '\0';
    }
}

static screen_id editor_input(uint32_t key) {
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:          /* Q: save, and stay if it failed */
        multitap_reset(&s_mt);
        s_save_failed = save_note() != 0;
        if (!s_save_failed) {
            s_editing = 0;
            s_loaded = 0;
            s_selected = s_text[0] ? 1 : 0;   /* the saved note is now first */
        }
        break;
    case KEY_ACTION_PRIMARY: case NCKEY_ENTER: case '\n':
        multitap_reset(&s_mt);
        type_char('\n');
        break;
    case KEY_ACTION_SECONDARY: case NCKEY_BACKSPACE: case 127: {
        size_t len = strlen(s_text);   /* a whole character, not one byte of it */
        while (len > 0 && ((unsigned char)s_text[len - 1] & 0xC0) == 0x80) s_text[--len] = '\0';
        multitap_backspace(&s_mt, 0, s_text);
        break;
    }
    case KEY_SOFT_RIGHT_ACTION: case '#':
        multitap_toggle_case(&s_mt);
        break;
    default:
        if ((key >= '0' && key <= '9') || key == '*') {
            multitap_apply_key(&s_mt, key, 0, s_text, sizeof(s_text));
        } else if (key >= 32 && key <= 126) {
            multitap_reset(&s_mt);
            type_char((char)key);
        }
    }
    return s_self;
}

static screen_id screen_notes_input(uint32_t key) {
    if (s_editing) return editor_input(key);
    if (s_asking_delete) {              /* [A] YES, anything else is no */
        if (key == KEY_ACTION_PRIMARY || key == KEY_SOFT_RIGHT_ACTION || key == NCKEY_ENTER || key == '\n')
            cJSON_Delete(ipc_call("storage", "notes.delete", id_param(s_notes[s_selected - 1].id), NULL));
        s_asking_delete = 0;
        s_loaded = 0;
        return s_self;
    }
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        s_loaded = 0;                   /* fresh when opened again */
        return SCREEN_HOME;
    case NCKEY_UP:
        if (s_selected > 0) s_selected--;
        break;
    case NCKEY_DOWN:
        if (s_selected < s_count) s_selected++;
        break;
    case KEY_ACTION_PRIMARY: case KEY_SOFT_RIGHT_ACTION: case NCKEY_ENTER: case '\n':
        /* Storage would refuse one more: don't let it be typed. */
        if (s_reachable && (s_selected > 0 || s_count < MAX_NOTES)) open_note();
        break;
    case KEY_ACTION_SECONDARY:
        s_asking_delete = s_selected > 0;
        break;
    }
    return s_self;
}

static const bh_screen_t s_screen = {
    .name  = "NOTES",
    .order = 40,
    .mount = BH_MOUNT_HOME_MENU,
    .draw  = screen_notes_draw,
    .input = screen_notes_input,
};

__attribute__((constructor)) static void register_screen(void) {
    s_self = bh_register_screen(&s_screen);
}
