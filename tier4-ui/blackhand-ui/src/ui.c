#include "ui.h"
#include <stddef.h>

#define BH_MAX_SCREENS 16

static const bh_screen_t *s_screens[BH_MAX_SCREENS];
static int s_screen_count = 0;

screen_id bh_register_screen(const bh_screen_t *desc) {
    if (!desc || !desc->name || s_screen_count >= BH_MAX_SCREENS) return -1;
    s_screens[s_screen_count] = desc;
    return 2 + s_screen_count++;
}

const bh_screen_t *bh_screen_get(screen_id id) {
    int idx = id - 2;
    if (idx < 0 || idx >= s_screen_count) return NULL;
    return s_screens[idx];
}

int bh_screens_for_mount(bh_mount_t mount, screen_id *ids,
                         const bh_screen_t **descs, int max) {
    int count = 0;
    for (int i = 0; i < s_screen_count; i++) {
        if (s_screens[i]->mount != mount) continue;
        if (count >= max) break;
        screen_id id = 2 + i;
        int pos = count;
        while (pos > 0 && descs[pos - 1]->order > s_screens[i]->order) {
            ids[pos]   = ids[pos - 1];
            descs[pos] = descs[pos - 1];
            pos--;
        }
        ids[pos]   = id;
        descs[pos] = s_screens[i];
        count++;
    }
    return count;
}

void bh_notify_leave(screen_id id) {
    const bh_screen_t *s = bh_screen_get(id);
    if (s && s->on_leave) s->on_leave();
}

void bh_notify_lock(void) {
    screen_home_on_lock();
    screen_settings_on_lock();
    for (int i = 0; i < s_screen_count; i++) {
        if (s_screens[i]->on_lock) s_screens[i]->on_lock();
    }
}

int bh_any_screen_prevents_autolock(void) {
    for (int i = 0; i < s_screen_count; i++) {
        if (s_screens[i]->prevents_autolock && s_screens[i]->prevents_autolock())
            return 1;
    }
    return 0;
}

screen_id bh_screen_taking_over(void) {
    for (int i = 0; i < s_screen_count; i++) {
        if (s_screens[i]->takes_over && s_screens[i]->takes_over())
            return 2 + i;
    }
    return -1;
}

void bh_run_pre_wipe(void) {
    for (int i = 0; i < s_screen_count; i++) {
        if (s_screens[i]->on_pre_wipe) s_screens[i]->on_pre_wipe();
    }
}

int bh_run_wipe(void) {
    int rc = 0;
    for (int i = 0; i < s_screen_count; i++) {
        if (s_screens[i]->on_wipe && s_screens[i]->on_wipe() != 0)
            rc = -1;
    }
    return rc;
}
