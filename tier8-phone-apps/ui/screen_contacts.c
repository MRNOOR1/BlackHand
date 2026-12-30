/* CONTACTS: names on numbers, kept by storage.
 *   List: NEW CONTACT, then A to Z. W/S pick, a digit jumps to its letters,
 *   A opens, Q home.
 *   A contact: W/S pick CALL, MESSAGE, EDIT or DELETE (asks first), A does
 *   it, Q back.
 *   New or edit: W/S switch between NAME and NUMBER. Name: digits multitap,
 *   E or # case. Number: digits, + first. D deletes, A saves, Q cancels. */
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

#define NAME_LEN 31
#define LIST_ROW (CONTENT_START_ROW + 2)

enum { LIST, CONTACT, EDIT };
static int s_view = LIST;
static int s_loaded, s_reachable, s_selected, s_top, s_action, s_asking_delete;

static char s_name[NAME_LEN + 1], s_number[NUMBER_MAX + 1];
static char s_original[24];       /* the number being edited; "" for a new contact */
static int s_field;               /* 0 name, 1 number */
static multitap_state s_mt;
static char s_note[32];
static int64_t s_note_until;

static const char *const ACTIONS[] = {"CALL", "MESSAGE", "EDIT", "DELETE"};

static void note(const char *text) {
    snprintf(s_note, sizeof(s_note), "%s", text);
    s_note_until = bh_now_ms() + 3000;
}

static void load(void) {
    s_reachable = phone_contacts_load() == 0;
    s_loaded = 1;
    if (s_selected > phone_contacts_n) s_selected = phone_contacts_n;
}

static const phone_contact_t *picked(void) {
    return s_selected > 0 && s_selected <= phone_contacts_n ? &phone_contacts[s_selected - 1] : NULL;
}

static const char *name_at(int i) { return i ? phone_contacts[i - 1].name : ""; }

static screen_id open_edit(const char *name, const char *number, const char *original) {
    snprintf(s_name, sizeof(s_name), "%s", name);
    snprintf(s_number, sizeof(s_number), "%s", number);
    snprintf(s_original, sizeof(s_original), "%s", original);
    s_field = name[0] && !number[0];   /* the name, unless only the number is missing */
    multitap_init(&s_mt);
    s_view = EDIT;
    return s_self;
}

screen_id contacts_open_new(const char *number) { return open_edit("", number, ""); }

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
    for (int i = s_top; i <= phone_contacts_n && i - s_top < visible; i++)
        bh_list_item(phone, LIST_ROW + i - s_top, CONTENT_COL, width,
                     i ? phone_contacts[i - 1].name : "NEW CONTACT", "", i == s_selected);
    if (picked()) ghost_text(phone, bottom - 1, CONTENT_COL, theme_text_muted(), picked()->number);
    ghost_softkeys(phone, "[Back]", "[Open]");
}

static void draw_contact(struct ncplane *phone, int bottom, int width) {
    const phone_contact_t *c = picked();
    if (!c) { s_view = LIST; return; }
    ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_muted(), c->number);
    for (int i = 0; i < 4; i++)
        bh_list_item(phone, LIST_ROW + 2 + i, CONTENT_COL, width, ACTIONS[i], "", i == s_action);
    if (bh_now_ms() < s_note_until) ghost_text(phone, bottom - 1, CONTENT_COL, theme_destruct_text(), s_note);
    ghost_softkeys(phone, "[Back]", "");
    if (s_asking_delete) ghost_confirm_popup(phone, "DELETE CONTACT?", 1);
}

static void draw_edit(struct ncplane *phone, int bottom, int width) {
    char line[48], fitted[48];
    ghost_text(phone, LIST_ROW, CONTENT_COL, theme_text_muted(), "NAME");
    snprintf(line, sizeof(line), "%s%s", s_name, s_field == 0 ? "_" : "");
    bh_utf8_fit(fitted, sizeof(fitted), line, width);
    ghost_text(phone, LIST_ROW + 1, CONTENT_COL, s_field == 0 ? theme_text_primary() : theme_text_muted(), fitted);
    ghost_text(phone, LIST_ROW + 3, CONTENT_COL, theme_text_muted(), "NUMBER");
    snprintf(line, sizeof(line), "%s%s", s_number, s_field == 1 ? "_" : "");
    ghost_text(phone, LIST_ROW + 4, CONTENT_COL, s_field == 1 ? theme_text_primary() : theme_text_muted(), line);
    if (bh_now_ms() < s_note_until) ghost_text(phone, bottom - 1, CONTENT_COL, theme_destruct_text(), s_note);
    else ghost_text(phone, bottom - 1, CONTENT_COL, theme_text_muted(), "A SAVE");
    ghost_softkeys(phone, "[Cancel]", s_field ? "" : s_mt.uppercase ? "[ABC]" : "[abc]");
}

static void screen_contacts_draw(struct ncplane *phone) {
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int bottom = (int)rows - 3, width = INNER_WIDTH(cols);
    char title[40] = "CONTACTS";

    if (!s_loaded) load();
    if (s_view == CONTACT && picked()) bh_utf8_fit(title, sizeof(title), picked()->name, width);
    if (s_view == EDIT) snprintf(title, sizeof(title), "%s", s_original[0] ? "EDIT CONTACT" : "NEW CONTACT");
    bh_header(phone, title);
    if (s_view == LIST) draw_list(phone, bottom, width);
    else if (s_view == CONTACT) draw_contact(phone, bottom, width);
    else draw_edit(phone, bottom, width);
}

/* ── keys ── */

static int yes(uint32_t key) { return key == KEY_ACTION_PRIMARY || key == NCKEY_ENTER || key == '\n'; }

/* The list again, on the contact with this number if there is one. */
static screen_id back_to_list(const char *number) {
    load();
    s_view = LIST;
    for (int i = 0; number && i < phone_contacts_n; i++)
        if (phone_same_number(number, phone_contacts[i].number)) s_selected = i + 1;
    return s_self;
}

static void save(void) {
    cJSON *p = cJSON_CreateObject(), *r;
    if (!s_name[0] || !s_number[0]) { note(s_name[0] ? "TYPE A NUMBER" : "TYPE A NAME"); cJSON_Delete(p); return; }
    cJSON_AddStringToObject(p, "name", s_name);
    cJSON_AddStringToObject(p, "number", s_number);
    if (s_original[0]) cJSON_AddStringToObject(p, "original_number", s_original);
    r = ipc_call("storage", "contacts.save", p, NULL);
    if (!r) { note("NOT SAVED"); return; }   /* a number storage can't read, mostly */
    cJSON_Delete(r);
    back_to_list(s_number);
}

static screen_id edit_input(uint32_t key) {
    char *buf = s_field ? s_number : s_name;
    size_t n = strlen(buf);
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        return back_to_list(s_original[0] ? s_original : NULL);
    case NCKEY_UP: case NCKEY_DOWN:
        multitap_reset(&s_mt);
        s_field = !s_field;
        break;
    case KEY_ACTION_PRIMARY: case NCKEY_ENTER: case '\n':
        multitap_reset(&s_mt);
        save();
        break;
    case KEY_ACTION_SECONDARY: case NCKEY_BACKSPACE: case 127:
        if (s_field) { if (n) s_number[n - 1] = '\0'; break; }
        while (n > 0 && ((unsigned char)s_name[n - 1] & 0xC0) == 0x80) s_name[--n] = '\0';
        multitap_backspace(&s_mt, 0, s_name);
        break;
    case KEY_SOFT_RIGHT_ACTION: case '#':
        if (!s_field) multitap_toggle_case(&s_mt);
        break;
    default:
        if (s_field) {
            if (n < NUMBER_MAX && ((key >= '0' && key <= '9') || (key == '+' && n == 0))) {
                s_number[n] = (char)key;
                s_number[n + 1] = '\0';
            }
        } else if ((key >= '0' && key <= '9') || key == '*') {
            multitap_apply_key(&s_mt, key, 0, s_name, sizeof(s_name));
        } else if (key >= 32 && key <= 126 && n < NAME_LEN) {
            multitap_reset(&s_mt);
            s_name[n] = (char)key;
            s_name[n + 1] = '\0';
        }
    }
    return s_self;
}

static screen_id contact_input(uint32_t key) {
    const phone_contact_t *c = picked();
    if (!c) return back_to_list(NULL);
    if (s_asking_delete) {   /* [A] YES, anything else is no */
        s_asking_delete = 0;
        if (!yes(key)) return s_self;
        cJSON *p = cJSON_CreateObject(), *r;
        cJSON_AddStringToObject(p, "number", c->number);
        r = ipc_call("storage", "contacts.delete", p, NULL);
        if (!r) { note("NOT DELETED"); return s_self; }
        cJSON_Delete(r);
        return back_to_list(NULL);
    }
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        return back_to_list(c->number);
    case NCKEY_UP:
        if (s_action > 0) s_action--;
        break;
    case NCKEY_DOWN:
        if (s_action < 3) s_action++;
        break;
    case KEY_ACTION_PRIMARY: case NCKEY_ENTER: case '\n':
        if (s_action == 0) {   /* the PHONE screen comes to the front for the call */
            const char *why = phone_problem();
            cJSON *p, *r;
            if (why) { note(why); break; }
            p = cJSON_CreateObject();
            cJSON_AddStringToObject(p, "number", c->number);
            r = ipc_call("modem", "call.dial", p, NULL);
            if (!r) note("CALL FAILED");
            cJSON_Delete(r);
            phone_status_now();
        } else if (s_action == 1) {
            char number[24];
            snprintf(number, sizeof(number), "%s", c->number);
            s_view = LIST;
            return messages_open(number);
        } else if (s_action == 2) {
            return open_edit(c->name, c->number, c->number);
        } else {
            s_asking_delete = 1;
        }
        break;
    }
    return s_self;
}

static screen_id screen_contacts_input(uint32_t key) {
    if (s_view == EDIT) return edit_input(key);
    if (s_view == CONTACT) return contact_input(key);
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        s_loaded = 0;
        return SCREEN_HOME;
    case NCKEY_UP:
        if (s_selected > 0) s_selected--;
        break;
    case NCKEY_DOWN:
        if (s_selected < phone_contacts_n) s_selected++;
        break;
    case KEY_ACTION_PRIMARY: case KEY_SOFT_RIGHT_ACTION: case NCKEY_ENTER: case '\n':
        if (!s_reachable) break;
        if (!picked()) return open_edit("", "", "");
        s_action = 0;
        s_view = CONTACT;
        break;
    default:
        s_selected = multitap_jump(key, name_at, phone_contacts_n + 1, s_selected);
    }
    return s_self;
}

static void screen_contacts_on_leave(void) {
    s_view = LIST;
    s_loaded = 0;
    s_asking_delete = 0;
}

static const bh_screen_t s_screen = {
    .name  = "CONTACTS",
    .order = 7,
    .mount = BH_MOUNT_HOME_MENU,
    .draw  = screen_contacts_draw,
    .input = screen_contacts_input,
    .on_leave = screen_contacts_on_leave,
    .on_lock = screen_contacts_on_leave,
};

__attribute__((constructor)) static void register_screen(void) {
    s_self = bh_register_screen(&s_screen);
}
