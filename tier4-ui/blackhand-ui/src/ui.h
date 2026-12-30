/* The screens and registration ABI. Core screens are SCREEN_HOME (0) and
 * SCREEN_SETTINGS (1); higher-tier screens register via bh_register_screen(). */
#ifndef BLACKHAND_UI_H
#define BLACKHAND_UI_H

#include <notcurses/notcurses.h>
#include <stdint.h>
#include <time.h>

#include "config.h"

typedef int screen_id;
#define SCREEN_HOME     0
#define SCREEN_SETTINGS 1

typedef enum {
    BH_MOUNT_NONE = 0,
    BH_MOUNT_HOME_MENU,         /* Home menu entry */
    BH_MOUNT_SETTINGS_SUBMENU,  /* Settings > Connectivity entry */
} bh_mount_t;

typedef struct {
    const char *name;
    int         order;          /* deterministic menu sort order */
    bh_mount_t  mount;
    void      (*draw)(struct ncplane *plane);
    screen_id (*input)(uint32_t key);
    void      (*on_leave)(void);
    void      (*on_lock)(void);
    int       (*prevents_autolock)(void);
    void      (*on_pre_wipe)(void);
    int       (*on_wipe)(void); /* 0 on success, -1 on failure */
    int       (*takes_over)(void); /* 1: come to the front now (an incoming call), even when locked */
    const char *(*badge)(void);    /* a short note on its home menu row ("2 NEW"), or NULL */
} bh_screen_t;

screen_id bh_register_screen(const bh_screen_t *desc);
const bh_screen_t *bh_screen_get(screen_id id);
int bh_screens_for_mount(bh_mount_t mount, screen_id *ids,
                         const bh_screen_t **descs, int max);

void bh_notify_leave(screen_id id);
void bh_notify_lock(void);
int  bh_any_screen_prevents_autolock(void);
/* The first screen whose takes_over says 1, or -1. */
screen_id bh_screen_taking_over(void);
void bh_run_pre_wipe(void);
int  bh_run_wipe(void);

static inline int64_t bh_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

typedef struct {
    int      backend_has_press;
    uint32_t last_key;
    int64_t  last_ms;
} bh_key_filter_t;

static inline int bh_should_dispatch_key(bh_key_filter_t *f, uint32_t key,
                                         int evtype, int64_t now_ms) {
    if (key == 0) return 0;
    if (evtype == NCTYPE_PRESS) f->backend_has_press = 1;
    if (evtype == NCTYPE_RELEASE && f->backend_has_press) return 0;
    if (evtype == NCTYPE_REPEAT &&
        !(key == NCKEY_UP || key == NCKEY_DOWN ||
          key == KEY_ACTION_SECONDARY || key == NCKEY_BACKSPACE || key == 127)) {
        return 0;
    }
    int64_t delta = now_ms - f->last_ms;
    if (f->last_key == key && delta >= 0 && delta < 45) return 0;
    f->last_key = key;
    f->last_ms  = now_ms;
    return 1;
}

void screen_home_draw(struct ncplane *phone);
screen_id screen_home_input(uint32_t key);
void screen_home_on_lock(void);

void screen_settings_draw(struct ncplane *phone);
screen_id screen_settings_input(uint32_t key);
void screen_settings_on_lock(void);
/* POWER OFF or RESTART confirmed: the command for main.c to run, else NULL. */
const char *screen_settings_take_power_request(void);
void screen_settings_power_failed(void);

#endif /* BLACKHAND_UI_H */
