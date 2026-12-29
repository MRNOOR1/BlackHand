/* See audio.h. */
#include "audio.h"

#include <stdio.h>
#include <string.h>

#include "config.h"
#include "draw_utils.h"
#include "ipc.h"
#include "ui.h"
#include "services/theme_service.h"

static audio_status_t s;
static int64_t s_asked_ms = -1000000;

static int num(cJSON *r, const char *key) {
    cJSON *v = cJSON_GetObjectItem(r, key);
    return cJSON_IsNumber(v) ? v->valueint : 0;
}

static void str(char *out, size_t size, cJSON *r, const char *key) {
    const char *v = cJSON_GetStringValue(cJSON_GetObjectItem(r, key));
    snprintf(out, size, "%s", v ? v : "");
}

const audio_status_t *audio_status(int max_age_ms) {
    if (bh_now_ms() - s_asked_ms < max_age_ms) return &s;
    char dir[8];
    cJSON *r = ipc_call("audio", "status", NULL, NULL);
    memset(&s, 0, sizeof(s));
    if (r) {
        s.reachable = 1;
        s.paused = cJSON_IsTrue(cJSON_GetObjectItem(r, "paused"));
        s.recording = cJSON_IsTrue(cJSON_GetObjectItem(r, "recording"));
        s.record_error = cJSON_IsTrue(cJSON_GetObjectItem(r, "record_error"));
        s.elapsed_ms = num(r, "elapsed_ms");
        s.length_ms = num(r, "length_ms");
        s.record_ms = num(r, "record_ms");
        s.level = num(r, "level");
        s.volume = num(r, "volume");
        str(dir, sizeof(dir), r, "dir");
        if (!strcmp(dir, "music")) str(s.music, sizeof(s.music), r, "name");
        if (!strcmp(dir, "memos")) str(s.memo, sizeof(s.memo), r, "name");
        str(s.folder, sizeof(s.folder), r, "folder");
        str(s.error, sizeof(s.error), r, "error");
        cJSON_Delete(r);
    }
    s_asked_ms = bh_now_ms();
    return &s;
}

int audio_call(const char *method, const char *name, const char *folder) {
    cJSON *p = cJSON_CreateObject();
    if (name) cJSON_AddStringToObject(p, "name", name);
    if (folder && folder[0]) cJSON_AddStringToObject(p, "folder", folder);
    cJSON *r = ipc_call("audio", method, p, NULL);
    cJSON_Delete(r);
    s_asked_ms = -1000000;
    return r ? 0 : -1;
}

void audio_bar(struct ncplane *n, int row, int col, int width, int done, int total) {
    int full = total > 0 ? (int)((int64_t)width * done / total) : 0;
    if (full > width) full = width;
    ghost_hline(n, row, col, full, "█", theme_text_primary());
    ghost_hline(n, row, col + full, width - full, "░", theme_border());
}

void audio_progress(struct ncplane *n, int row, int width, const audio_status_t *a) {
    char at[16], length[16] = "";
    int secs = a->elapsed_ms / 1000, all = a->length_ms / 1000;
    if (all > 0 && secs > all) secs = all;   /* the length of an MP3 is an estimate */
    snprintf(at, sizeof(at), "%d:%02d", secs / 60, secs % 60);
    if (all > 0) snprintf(length, sizeof(length), "%d:%02d", all / 60, all % 60);
    int left = (int)strlen(at) + 1, right = all > 0 ? (int)strlen(length) + 1 : 0;
    ghost_text(n, row, CONTENT_COL, theme_text_primary(), at);
    audio_bar(n, row, CONTENT_COL + left, width - left - right, secs, all);
    if (all > 0) ghost_text(n, row, CONTENT_COL + width - right + 1, theme_text_muted(), length);
}
