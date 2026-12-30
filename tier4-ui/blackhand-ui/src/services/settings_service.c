/* The UI's settings live in storage, /data/settings/<group>.json. They are
 * kept in memory and each change is written through. Storage is a service
 * like the UI and may answer after it: until security.json loads, the phone
 * counts as locked; the groups load independently so a corrupt appearance.json
 * never prevents loading or unlocking hand_white. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "settings_service.h"
#include "../config.h"
#include "../ui.h"
#include "ipc.h"

#include <string.h>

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
    { "sound",      SETTINGS_KEY_SILENT,      0,                            0,                            0, 1 },
    { "sound",      SETTINGS_KEY_RINGER,      SETTINGS_DEFAULT_RINGER,      SETTINGS_DEFAULT_RINGER,      1, 3 },
};
#define SETTING_COUNT (int)(sizeof(g_settings) / sizeof(g_settings[0]))

static struct {
    const char *name;
    int loaded;
    int64_t next_try;
} g_groups[] = { { .name = "security" }, { .name = "appearance" }, { .name = "sound" } };
#define GROUP_COUNT (int)(sizeof(g_groups) / sizeof(g_groups[0]))
#define SECURITY 0

static int g_save_failed;
static int64_t g_save_failed_ms;

static setting_t *find(const char *key) {
    for (int i = 0; i < SETTING_COUNT; i++)
        if (strcmp(g_settings[i].key, key) == 0) return &g_settings[i];
    return NULL;
}

static int clamp(const setting_t *s, int v) {
    return v < s->min ? s->min : v > s->max ? s->max : v;
}

/* Each group loads on its own, once storage answers. */
static void load(void) {
    for (int g = 0; g < GROUP_COUNT; g++) {
        int64_t now = bh_now_ms();
        if (g_groups[g].loaded || now < g_groups[g].next_try) continue;
        g_groups[g].next_try = now + 1000;

        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "group", g_groups[g].name);
        cJSON *res = ipc_call("storage", "settings.get", p, NULL);
        if (!res) continue;

        for (int i = 0; i < SETTING_COUNT; i++) {
            setting_t *s = &g_settings[i];
            if (strcmp(s->group, g_groups[g].name) != 0) continue;
            cJSON *v = cJSON_GetObjectItem(res, s->key);
            if (cJSON_IsBool(v))        s->value = cJSON_IsTrue(v);
            else if (cJSON_IsNumber(v)) s->value = clamp(s, v->valueint);
        }
        cJSON_Delete(res);
        g_groups[g].loaded = 1;
        g_save_failed = 0;
    }
}

static int save(setting_t *s, int value) {
    s->value = clamp(s, value);
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "group", s->group);
    cJSON_AddStringToObject(p, "key", s->key);
    if (s->max == 1) cJSON_AddBoolToObject(p, "value", s->value);
    else             cJSON_AddNumberToObject(p, "value", s->value);
    int err;
    cJSON_Delete(ipc_call("storage", "settings.set", p, &err));
    if (err != IPC_OK) {
        g_save_failed = 1;
        g_save_failed_ms = bh_now_ms();
        return -1;
    }
    g_save_failed = 0;
    return 0;
}

void settings_service_init(void) { load(); }

bool settings_service_get_bool(const char *key) {
    load();
    /* Fail closed: until security.json loads from storage, the phone is locked. */
    if (!g_groups[SECURITY].loaded && strcmp(key, SETTINGS_KEY_HAND_WHITE) == 0) return true;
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

int settings_service_get_int(const char *key) {
    load();
    setting_t *s = find(key);
    return s ? s->value : 0;
}

void settings_service_set_int(const char *key, int value) {
    load();
    setting_t *s = find(key);
    if (s) save(s, value);
}

/* After storage.wipe: the defaults, written back so storage holds them too. */
int settings_service_reset_defaults(void) {
    int rc = 0;
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (save(&g_settings[i], g_settings[i].def) != 0) rc = -1;
    }
    if (rc != 0) {
        g_save_failed = 1;
        g_save_failed_ms = bh_now_ms();
    } else {
        g_save_failed = 0;
        for (int g = 0; g < GROUP_COUNT; g++) g_groups[g].loaded = 1;
    }
    return rc;
}

int settings_service_save_failed(void) {
    if (g_save_failed && bh_now_ms() - g_save_failed_ms >= 4000)
        g_save_failed = 0;
    return g_save_failed;
}
