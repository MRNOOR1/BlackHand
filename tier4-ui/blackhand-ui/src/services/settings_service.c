/* The UI's settings live in storage, /data/settings/<group>.json. They are
 * kept in memory and each change is written through. Storage is a service
 * like the UI and may answer after it: until it does, the phone counts as
 * locked, the other defaults apply, loading is retried (at most once a
 * second), and a change that can't be written shows "SETTINGS NOT SAVED". */
#define _POSIX_C_SOURCE 200809L
#include "settings_service.h"
#include "../config.h"
#include "ipc.h"

#include <string.h>
#include <time.h>

typedef struct {
    const char *group, *key;
    int value, def, min, max;
} setting_t;

static setting_t g_settings[] = {
    { "appearance", SETTINGS_KEY_NIGHT_MODE,  SETTINGS_DEFAULT_NIGHT_MODE,  SETTINGS_DEFAULT_NIGHT_MODE,  0, 1 },
    { "appearance", SETTINGS_KEY_TIMEOUT_SEC, SETTINGS_DEFAULT_TIMEOUT_SEC, SETTINGS_DEFAULT_TIMEOUT_SEC,
      SETTINGS_MIN_TIMEOUT_SEC, SETTINGS_MAX_TIMEOUT_SEC },
    /* Hand white is the lock: kept across a reboot. */
    { "security",   SETTINGS_KEY_HAND_WHITE,  SETTINGS_DEFAULT_HAND_WHITE,  SETTINGS_DEFAULT_HAND_WHITE,  0, 1 },
};
#define SETTING_COUNT (int)(sizeof(g_settings) / sizeof(g_settings[0]))

static int g_loaded, g_save_failed;
static time_t g_next_try;

static setting_t *find(const char *key) {
    for (int i = 0; i < SETTING_COUNT; i++)
        if (strcmp(g_settings[i].key, key) == 0) return &g_settings[i];
    return NULL;
}

static int clamp(const setting_t *s, int v) {
    return v < s->min ? s->min : v > s->max ? s->max : v;
}

/* Reads both groups once storage answers; if either can't be read (storage
 * down, or a corrupt file) the defaults stay and it is tried again later. */
static void load(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (g_loaded || now.tv_sec < g_next_try) return;
    g_next_try = now.tv_sec + 1;

    static const char *names[2] = { "appearance", "security" };
    cJSON *groups[2] = { NULL, NULL };
    for (int g = 0; g < 2; g++) {
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "group", names[g]);
        groups[g] = ipc_call("storage", "settings.get", p, NULL);
        if (!groups[g]) {
            cJSON_Delete(groups[0]);
            return;
        }
    }
    for (int i = 0; i < SETTING_COUNT; i++) {
        setting_t *s = &g_settings[i];
        cJSON *v = cJSON_GetObjectItem(groups[strcmp(s->group, names[1]) == 0], s->key);
        if (cJSON_IsBool(v))        s->value = cJSON_IsTrue(v);
        else if (cJSON_IsNumber(v)) s->value = clamp(s, v->valueint);
    }
    cJSON_Delete(groups[0]);
    cJSON_Delete(groups[1]);
    g_loaded = 1;
}

static void save(setting_t *s, int value) {
    s->value = clamp(s, value);
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "group", s->group);
    cJSON_AddStringToObject(p, "key", s->key);
    if (s->max == 1) cJSON_AddBoolToObject(p, "value", s->value);
    else             cJSON_AddNumberToObject(p, "value", s->value);
    int err;
    cJSON_Delete(ipc_call("storage", "settings.set", p, &err));
    g_save_failed = err != IPC_OK;
}

void settings_service_init(void) { load(); }

bool settings_service_get_bool(const char *key) {
    load();
    /* Fail closed: until storage answers, the phone is locked. */
    if (!g_loaded && strcmp(key, SETTINGS_KEY_HAND_WHITE) == 0) return true;
    setting_t *s = find(key);
    return s && s->value;
}

void settings_service_set_bool(const char *key, bool enabled) {
    load();
    setting_t *s = find(key);
    if (s) save(s, enabled);
}

void settings_service_toggle_by_key(const char *key) {
    load();
    setting_t *s = find(key);
    if (s) save(s, !s->value);
}

int settings_service_get_timeout_sec(void) {
    load();
    return find(SETTINGS_KEY_TIMEOUT_SEC)->value;
}

/* After storage.wipe: the defaults, written back so storage holds them too. */
void settings_service_reset_defaults(void) {
    for (int i = 0; i < SETTING_COUNT; i++) save(&g_settings[i], g_settings[i].def);
    g_loaded = 1;
}

int settings_service_save_failed(void) { return g_save_failed; }
