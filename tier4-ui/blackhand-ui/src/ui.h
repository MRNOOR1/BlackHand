/* The screens. Each has a draw function, called by main.c's loop with the
 * screen plane, and an input function that takes a key and returns the
 * screen to show next. */
#ifndef BLACKHAND_UI_H
#define BLACKHAND_UI_H

#include <notcurses/notcurses.h>
#include <stdint.h>

typedef enum {
    SCREEN_HOME = 0,
    SCREEN_SETTINGS,
#ifdef BLACKHAND_BT
    SCREEN_BLUETOOTH,   /* tier 5's, see tier5-bluetooth/ui/bluetooth.h */
#endif
#ifdef BLACKHAND_APPS
    SCREEN_NOTES,       /* tier 6's, see tier6-apps/ui/apps.h */
    SCREEN_MUSIC,
    SCREEN_MEMOS,
#endif
#ifdef BLACKHAND_PHONE
    SCREEN_CALLS,       /* tier 7's phone apps, see tier7-phone/ui/phone.h */
    SCREEN_MESSAGES,
    SCREEN_CONTACTS,
#endif
} screen_id;

void screen_home_draw(struct ncplane *phone);
screen_id screen_home_input(uint32_t key);

void screen_settings_draw(struct ncplane *phone);
screen_id screen_settings_input(uint32_t key);
int screen_settings_is_pin_entry_mode(void);
/* POWER OFF confirmed: main.c saves what it must, then signals PID 1. */
int screen_settings_take_poweroff_request(void);
void screen_settings_poweroff_failed(void);

#endif /* BLACKHAND_UI_H */
