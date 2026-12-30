/* MESSAGES: SMS conversations, from storage; sent through the modem daemon.
 *   List: NEW MESSAGE, then a conversation per number, newest first. W/S
 *   pick, A opens, D deletes a conversation (asks first), Q home.
 *   Conversation: theirs on the left, yours indented. W/S scroll, A or E
 *   reply (not to a name, like "Vodafone"), D deletes it, Q back. Opening it
 *   marks it read.
 *   New message: digits type a number, or W/S pick a contact; A next.
 *   Typing: digits multitap, * punctuation, D deletes, E or # case, A sends,
 *   Q back. What's typed and not sent is kept as the draft.
 * Home shows the unread count. */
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
#include "services/multitap_service.h"
#include "services/theme_service.h"

static screen_id s_self;

#define THREADS_MAX  50
#define SENDER_MAX   47          /* a number, or a name ("Vodafone"), in bytes */
#define MSGS_MAX     30          /* the newest, in a conversation */
#define BODY_MAX     1024        /* shown of each; storage keeps all */
#define TEXT_MAX     459         /* three SMS parts */
#define LINES_MAX    400
#define LIST_ROW     (CONTENT_START_ROW + 2)

enum { LIST, THREAD, TO, COMPOSE };
static int s_view = LIST;

static struct { char number[SENDER_MAX + 1], body[64]; double ts; int unread; } s_threads[THREADS_MAX];
static int s_threads_n, s_loaded, s_reachable, s_selected, s_top;

static char s_number[SENDER_MAX + 1];     /* the conversation open */
static struct { char body[BODY_MAX + 1]; int mine; } s_msgs[MSGS_MAX];
static int s_msgs_n, s_scroll;
static int64_t s_thread_ms;

static char s_to[NUMBER_MAX + 1];         /* NEW MESSAGE: the typed number */
static int s_to_pick;                     /* or the contact picked: index + 1 */
static char s_text[TEXT_MAX + 1];
static char s_sent[TEXT_MAX + 1];    /* the text going out: back to the draft if it fails */
static multitap_state s_mt;
static int s_asking_delete, s_sending;
static char s_note[32];
static int64_t s_note_until;

static char s_badge[16];
static int64_t s_badge_ms = -1000000;

static void note(const char *text) {
    snprintf(s_note, sizeof(s_note), "%s", text);
    s_note_until = bh_now_ms() + 3000;
}

static cJSON *number_param(const char *number) {
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "number", number);
    return p;
}

static void load_threads(void) {
    cJSON *list = ipc_call("storage", "history.sms_threads", NULL, NULL), *t;
    s_threads_n = 0;
    cJSON_ArrayForEach(t, list) {
        const char *num = cJSON_GetStringValue(cJSON_GetObjectItem(t, "number"));
        const char *body = cJSON_GetStringValue(cJSON_GetObjectItem(t, "last_body"));
        if (!num || s_threads_n == THREADS_MAX) continue;
        snprintf(s_threads[s_threads_n].number, sizeof(s_threads[0].number), "%s", num);
        snprintf(s_threads[s_threads_n].body, sizeof(s_threads[0].body), "%s", body ? body : "");
        s_threads[s_threads_n].ts = cJSON_GetNumberValue(cJSON_GetObjectItem(t, "last_ts"));
        s_threads[s_threads_n++].unread = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(t, "unread"));
    }
    s_reachable = list != NULL;
    s_loaded = 1;
    cJSON_Delete(list);
    phone_contacts_load();
    if (s_selected > s_threads_n) s_selected = s_threads_n;
}

/* The open conversation, again; marked read if anything in it isn't. */
static void load_thread(void) {
    cJSON *list = ipc_call("storage", "history.sms_list", number_param(s_number), NULL), *m;
    int n = cJSON_GetArraySize(list), unread = 0, i = 0;
    s_msgs_n = 0;
    cJSON_ArrayForEach(m, list) {
        if (i++ < n - MSGS_MAX) continue;
        const char *body = cJSON_GetStringValue(cJSON_GetObjectItem(m, "body"));
        const char *dir = cJSON_GetStringValue(cJSON_GetObjectItem(m, "direction"));
        snprintf(s_msgs[s_msgs_n].body, sizeof(s_msgs[0].body), "%s", body ? body : "");
        s_msgs[s_msgs_n++].mine = dir && !strcmp(dir, "out");
    }
    cJSON_ArrayForEach(m, list)
        unread += cJSON_GetNumberValue(cJSON_GetObjectItem(m, "read")) == 0;
    cJSON_Delete(list);
    if (unread) {
        cJSON_Delete(ipc_call("storage", "history.mark_read", number_param(s_number), NULL));
        s_badge_ms = -1000000;
    }
    s_thread_ms = bh_now_ms();
}

static const char *screen_messages_badge(void) {
    if (bh_now_ms() - s_badge_ms >= 2000) {
        cJSON *list = ipc_call("storage", "history.sms_threads", NULL, NULL), *t;
        int n = 0;
        cJSON_ArrayForEach(t, list) n += (int)cJSON_GetNumberValue(cJSON_GetObjectItem(t, "unread"));
        cJSON_Delete(list);
        s_badge_ms = bh_now_ms();
        if (n) snprintf(s_badge, sizeof(s_badge), "%d NEW", n);
        else s_badge[0] = '\0';
    }
    return s_badge[0] ? s_badge : NULL;
}

/* A name: nothing to reply to, and never a contact's number. */
static int is_name(const char *from) { return from[strspn(from, "+0123456789")] != '\0'; }

static void who(char *out, size_t size, const char *number, int width) {
    const char *name = is_name(number) ? NULL : phone_name_of(number);
    bh_utf8_fit(out, size, name ? name : number, width);
}

/* ── the draft: storage keeps one ── */

static void draft_load(void) {
    cJSON *d = ipc_call("storage", "draft.get", NULL, NULL);
    const char *num = cJSON_GetStringValue(cJSON_GetObjectItem(d, "number"));
    const char *body = cJSON_GetStringValue(cJSON_GetObjectItem(d, "body"));
    s_text[0] = '\0';
    if (num && body && phone_same_number(num, s_number)) snprintf(s_text, sizeof(s_text), "%s", body);
    cJSON_Delete(d);
}

static void draft_save(void) {
    cJSON *p = number_param(s_number);
    cJSON_AddStringToObject(p, "body", s_text);
    cJSON_Delete(ipc_call("storage", "draft.set", p, NULL));
}

static screen_id open_compose(void) {
    s_view = COMPOSE;
    multitap_init(&s_mt);
    draft_load();
    return s_self;
}

screen_id messages_open(const char *number) {
    snprintf(s_number, sizeof(s_number), "%s", number);
    phone_contacts_load();
    load_thread();
    s_scroll = 0;
    s_view = THREAD;
    return s_msgs_n || is_name(number) ? s_self : open_compose();
}

/* ── wrapping ── */

/* The bytes of s that fit in width columns, broken after a space if one is in the line. */
static int fit(const char *s, int width) {
    int i = 0, cols = 0, space = -1;
    while (s[i] && s[i] != '\n' && cols < width) {
        if (s[i] == ' ') space = i + 1;
        i++;
        while (((unsigned char)s[i] & 0xC0) == 0x80) i++;
        cols++;
    }
    return s[i] && s[i] != '\n' && s[i] != ' ' && space > 0 ? space : i;
}

typedef struct { const char *p; int len, mine; } line_t;

/* Appends s's lines; the next starts after the break, its space or newline dropped. */
static int wrap(line_t *out, int n, const char *s, int width, int mine) {
    while (n < LINES_MAX) {
        int len = fit(s, width);
        out[n++] = (line_t){ s, len, mine };
        s += len;
        if (*s == '\n' || *s == ' ') s++;
        if (!*s) break;
    }
    return n;
}

static void put_line(struct ncplane *phone, int row, int col, const line_t *l, uint32_t colour) {
    char raw[BODY_MAX + 1], shown[256];
    snprintf(raw, sizeof(raw), "%.*s", l->len, l->p);
    bh_utf8_fit(shown, sizeof(shown), raw, 40);
    ghost_text(phone, row, col, colour, shown);
}

/* ── drawing ── */

static void draw_list(struct ncplane *phone, int bottom, int width) {
    int visible = bottom - 1 - LIST_ROW;
    if (!s_reachable) {
        ghost_text(phone, LIST_ROW, CONTENT_COL, theme_destruct_text(), "STORAGE UNAVAILABLE");
        ghost_softkeys(phone, "[Back]", "");
        return;
    }
    if (s_selected < s_top) s_top = s_selected;
    if (s_selected >= s_top + visible) s_top = s_selected - visible + 1;
    for (int i = s_top; i <= s_threads_n && i - s_top < visible; i++) {
        char left[40] = "NEW MESSAGE", right[16] = "";
        if (i > 0) {
            who(left, sizeof(left), s_threads[i - 1].number, width - 9);
            if (s_threads[i - 1].unread) snprintf(right, sizeof(right), "%d NEW", s_threads[i - 1].unread);
            else phone_when(right, sizeof(right), s_threads[i - 1].ts);
        }
        bh_list_item(phone, LIST_ROW + i - s_top, CONTENT_COL, width, left, right, i == s_selected);
        if (i > 0 && s_threads[i - 1].unread && i != s_selected)
            ghost_text(phone, LIST_ROW + i - s_top, CONTENT_COL + width - (int)strlen(right),
                       theme_affirm_text(), right);
    }
    if (s_selected > 0) {
        char preview[64];
        bh_utf8_fit(preview, sizeof(preview), s_threads[s_selected - 1].body, width);
        ghost_text(phone, bottom - 1, CONTENT_COL, theme_text_muted(), preview);
    }
    ghost_softkeys(phone, "[Back]", "[Open]");
    if (s_asking_delete) ghost_confirm_popup(phone, "DELETE CONVERSATION?", 1);
}

/* The conversation, newest at the bottom; s_scroll lines up from there. */
static void draw_thread(struct ncplane *phone, int bottom, int width) {
    static line_t lines[LINES_MAX];
    int n = 0, rows = bottom - 1 - LIST_ROW;
    const phone_status_t *st = phone_status();
    int sending = s_sending && st->sms_queued > 0;

    if (s_sending && !sending) {   /* sent, or given up on: storage has it if sent */
        s_sending = 0;
        load_thread();
        if (st->sms_error[0]) {
            note("NOT SENT");
            if (!s_text[0]) { memcpy(s_text, s_sent, sizeof(s_text)); draft_save(); }
        }
    }
    if (bh_now_ms() - s_thread_ms >= 3000) load_thread();   /* replies arriving */
    for (int i = 0; i < s_msgs_n; i++) {
        if (i && n < LINES_MAX) lines[n++] = (line_t){ "", 0, 0 };
        n = wrap(lines, n, s_msgs[i].body, s_msgs[i].mine ? width - 3 : width - 1, s_msgs[i].mine);
    }
    if (s_scroll > n - rows) s_scroll = n - rows > 0 ? n - rows : 0;
    int first = n - rows - s_scroll;
    if (first < 0) first = 0;
    for (int l = first; l < n && l - first < rows; l++)
        put_line(phone, LIST_ROW + l - first, lines[l].mine ? CONTENT_COL + 3 : CONTENT_COL, &lines[l],
                 lines[l].mine ? theme_text_muted() : theme_text_primary());
    if (sending) ghost_text(phone, bottom - 1, CONTENT_COL, theme_text_muted(), "SENDING...");
    else if (bh_now_ms() < s_note_until) ghost_text(phone, bottom - 1, CONTENT_COL, theme_destruct_text(), s_note);
    ghost_softkeys(phone, "[Back]", is_name(s_number) ? "" : "[Reply]");
    if (s_asking_delete) ghost_confirm_popup(phone, "DELETE CONVERSATION?", 1);
}

static void draw_to(struct ncplane *phone, int bottom, int width) {
    char line[40];
    int first = LIST_ROW + 2, visible = bottom - first;
    snprintf(line, sizeof(line), "TO: %s_", s_to);
    ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_primary(), line);
    if (!phone_contacts_n) ghost_text(phone, first, CONTENT_COL, theme_text_muted(), "NO CONTACTS");
    int sel = s_to_pick - 1, top = sel >= visible ? sel - visible + 1 : 0;
    for (int i = top; i < phone_contacts_n && i - top < visible; i++)
        bh_list_item(phone, first + i - top, CONTENT_COL, width, phone_contacts[i].name, "", i == sel);
    if (bh_now_ms() < s_note_until) ghost_text(phone, LIST_ROW + 1, CONTENT_COL, theme_destruct_text(), s_note);
    ghost_softkeys(phone, "[Back]", "");
}

static void draw_compose(struct ncplane *phone, int bottom, int width) {
    static line_t lines[LINES_MAX];
    char head[40], shown[TEXT_MAX + 2], count[8];
    int rows = bottom - 1 - LIST_ROW - 1;
    who(head, sizeof(head), s_number, width - 8);
    ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_muted(), head);
    snprintf(count, sizeof(count), "%zu", strlen(s_text));
    ghost_text(phone, LIST_ROW, CONTENT_COL + width - (int)strlen(count), theme_text_muted(), count);
    snprintf(shown, sizeof(shown), "%s_", s_text);
    int n = wrap(lines, 0, shown, width, 0), first = n > rows ? n - rows : 0;
    for (int l = first; l < n; l++)
        put_line(phone, LIST_ROW + 1 + l - first, CONTENT_COL, &lines[l], theme_text_primary());
    if (bh_now_ms() < s_note_until) ghost_text(phone, bottom - 1, CONTENT_COL, theme_destruct_text(), s_note);
    else ghost_text(phone, bottom - 1, CONTENT_COL, theme_text_muted(), "A SEND");
    ghost_softkeys(phone, "[Back]", s_mt.uppercase ? "[ABC]" : "[abc]");
}

static void screen_messages_draw(struct ncplane *phone) {
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int bottom = (int)rows - 3, width = INNER_WIDTH(cols);
    char title[40] = "MESSAGES";

    if (s_view == LIST && !s_loaded) load_threads();
    if (s_view == THREAD) who(title, sizeof(title), s_number, width);
    if (s_view == TO) snprintf(title, sizeof(title), "NEW MESSAGE");
    bh_header(phone, title);
    if (s_view == LIST) draw_list(phone, bottom, width);
    else if (s_view == THREAD) draw_thread(phone, bottom, width);
    else if (s_view == TO) draw_to(phone, bottom, width);
    else draw_compose(phone, bottom, width);
}

/* ── keys ── */

static int yes(uint32_t key) { return key == KEY_ACTION_PRIMARY || key == NCKEY_ENTER || key == '\n'; }

static screen_id back_to_list(void) {
    s_view = LIST;
    s_loaded = 0;
    return s_self;
}

static void send_text(void) {
    const char *why = phone_problem();
    if (!why && strcmp(phone_status()->sim, "ready")) why = "SIM NOT READY";
    if (why) { note(why); return; }
    if (!s_text[0]) return;
    cJSON *p = number_param(s_number), *r;
    cJSON_AddStringToObject(p, "body", s_text);
    r = ipc_call("modem", "sms.send", p, NULL);
    if (!r) { note("NOT SENT"); return; }
    cJSON_Delete(r);
    memcpy(s_sent, s_text, sizeof(s_sent));
    s_text[0] = '\0';
    draft_save();   /* an empty body clears it */
    phone_status_now();
    s_sending = 1;
    s_scroll = 0;
    s_view = THREAD;
}

static screen_id compose_input(uint32_t key) {
    size_t len = strlen(s_text);
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        multitap_reset(&s_mt);
        draft_save();
        if (!s_msgs_n) return back_to_list();
        s_view = THREAD;
        break;
    case KEY_ACTION_PRIMARY: case NCKEY_ENTER: case '\n':
        multitap_reset(&s_mt);
        send_text();
        break;
    case KEY_ACTION_SECONDARY: case NCKEY_BACKSPACE: case 127:
        while (len > 0 && ((unsigned char)s_text[len - 1] & 0xC0) == 0x80) s_text[--len] = '\0';
        multitap_backspace(&s_mt, 0, s_text);
        break;
    case KEY_SOFT_RIGHT_ACTION: case '#':
        multitap_toggle_case(&s_mt);
        break;
    default:
        if ((key >= '0' && key <= '9') || key == '*') {
            multitap_apply_key(&s_mt, key, 0, s_text, sizeof(s_text));
        } else if (key >= 32 && key <= 126 && len < TEXT_MAX) {
            multitap_reset(&s_mt);
            s_text[len] = (char)key;
            s_text[len + 1] = '\0';
        }
    }
    return s_self;
}

static screen_id to_input(uint32_t key) {
    size_t n = strlen(s_to);
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        return back_to_list();
    case NCKEY_UP:
        if (s_to_pick > 1) s_to_pick--;
        break;
    case NCKEY_DOWN:
        if (s_to_pick < phone_contacts_n) s_to_pick++;
        break;
    case KEY_ACTION_SECONDARY: case NCKEY_BACKSPACE: case 127:
        if (n) s_to[n - 1] = '\0';
        break;
    case KEY_ACTION_PRIMARY: case NCKEY_ENTER: case '\n':
        if (n) return messages_open(s_to);
        if (s_to_pick) return messages_open(phone_contacts[s_to_pick - 1].number);
        note("TYPE OR PICK ONE");
        break;
    default:
        if (n < NUMBER_MAX && ((key >= '0' && key <= '9') || (key == '+' && n == 0))) {
            s_to[n] = (char)key;
            s_to[n + 1] = '\0';
            s_to_pick = 0;
        }
    }
    return s_self;
}

static screen_id screen_messages_input(uint32_t key) {
    if (s_asking_delete) {   /* [A] YES, anything else is no */
        const char *number = s_view == THREAD ? s_number : s_threads[s_selected - 1].number;
        s_asking_delete = 0;
        if (!yes(key)) return s_self;
        cJSON *r = ipc_call("storage", "history.messages_delete_thread", number_param(number), NULL);
        if (!r) note("NOT DELETED");
        cJSON_Delete(r);
        s_badge_ms = -1000000;
        return back_to_list();
    }
    if (s_view == COMPOSE) return compose_input(key);
    if (s_view == TO) return to_input(key);
    if (s_view == THREAD) {
        switch (key) {
        case KEY_SOFT_LEFT_ACTION: return back_to_list();
        case NCKEY_UP: s_scroll++; break;
        case NCKEY_DOWN: if (s_scroll > 0) s_scroll--; break;
        case KEY_ACTION_PRIMARY: case KEY_SOFT_RIGHT_ACTION: case NCKEY_ENTER: case '\n':
            return is_name(s_number) ? s_self : open_compose();
        case KEY_ACTION_SECONDARY: s_asking_delete = 1; break;
        }
        return s_self;
    }
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        s_loaded = 0;
        return SCREEN_HOME;
    case NCKEY_UP:
        if (s_selected > 0) s_selected--;
        break;
    case NCKEY_DOWN:
        if (s_selected < s_threads_n) s_selected++;
        break;
    case KEY_ACTION_PRIMARY: case KEY_SOFT_RIGHT_ACTION: case NCKEY_ENTER: case '\n':
        if (!s_reachable) break;
        if (s_selected > 0) return messages_open(s_threads[s_selected - 1].number);
        s_to[0] = '\0';
        s_to_pick = 0;
        s_view = TO;
        break;
    case KEY_ACTION_SECONDARY:
        s_asking_delete = s_selected > 0;
        break;
    }
    return s_self;
}

/* Leaving or locking keeps the draft, not the screen's place. */
static void screen_messages_on_leave(void) {
    if (s_view == COMPOSE) draft_save();
    s_view = LIST;
    s_loaded = 0;
    s_asking_delete = 0;
    s_sending = 0;
}

static const bh_screen_t s_screen = {
    .name  = "MESSAGES",
    .order = 6,
    .mount = BH_MOUNT_HOME_MENU,
    .draw  = screen_messages_draw,
    .input = screen_messages_input,
    .on_leave = screen_messages_on_leave,
    .on_lock = screen_messages_on_leave,
    .badge = screen_messages_badge,
};

__attribute__((constructor)) static void register_screen(void) {
    s_self = bh_register_screen(&s_screen);
}
