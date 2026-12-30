/* See region_service.h. */
#include "region_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ipc.h"
#include "../ui.h"
#include "../ui-ipcs/storage_ipc.h"

#ifndef LOCALTIME
#define LOCALTIME "/run/localtime"
#endif
#define ZONEINFO "/usr/share/zoneinfo/"

static char s_country[4], s_zone[REGION_ZONE_MAX];
static int s_loaded;
static int64_t s_next_ms;

static void apply_zone(void) {
    char path[sizeof(ZONEINFO) + REGION_ZONE_MAX];
    unlink(LOCALTIME);
    if (s_zone[0]) {
        snprintf(path, sizeof(path), ZONEINFO "%s", s_zone);
        if (symlink(path, LOCALTIME) != 0) perror(LOCALTIME);
        setenv("TZ", s_zone, 1);
    } else {
        unsetenv("TZ");
    }
    tzset();
}

static void copy(char *out, size_t size, const cJSON *group, const char *key) {
    const char *v = cJSON_GetStringValue(cJSON_GetObjectItem(group, key));
    snprintf(out, size, "%s", v ? v : "");
}

void region_tick(void) {
    if (s_loaded || bh_now_ms() < s_next_ms) return;
    s_next_ms = bh_now_ms() + 1000;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "group", "connectivity");
    cJSON *r = ipc_call("storage", "settings.get", p, NULL);
    if (!r) return;
    copy(s_country, sizeof(s_country), r, REGION_COUNTRY);
    copy(s_zone, sizeof(s_zone), r, REGION_ZONE);
    cJSON_Delete(r);
    s_loaded = 1;
    apply_zone();
}

void region_reload(void) { s_loaded = 0; s_next_ms = 0; }

const char *region_get(const char *key) {
    return strcmp(key, REGION_ZONE) ? s_country : s_zone;
}

int region_set(const char *key, const char *value) {
    if (storage_ipc_settings_set_str("connectivity", key, value) != 0) return -1;
    if (strcmp(key, REGION_ZONE)) {
        snprintf(s_country, sizeof(s_country), "%s", value);
    } else {
        snprintf(s_zone, sizeof(s_zone), "%s", value);
        apply_zone();
    }
    return 0;
}

int region_zones(const char *iso, char out[][REGION_ZONE_MAX], int max) {
    FILE *f = fopen(ZONEINFO "zone.tab", "r");   /* AU <tab> -3749+14458 <tab> Australia/Melbourne */
    char line[256], country[3];
    int n = 0;
    while (f && n < max && fgets(line, sizeof(line), f))
        if (sscanf(line, "%2s %*s %47s", country, out[n]) == 2 && !strcmp(country, iso)) n++;
    if (f) fclose(f);
    return n;
}
