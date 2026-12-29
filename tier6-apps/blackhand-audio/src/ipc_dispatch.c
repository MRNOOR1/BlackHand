/*
 * ipc_dispatch.c — blackhand-audio service dispatch table.
 *
 * JSON-RPC methods exposed by this service:
 *   ping            — returns "pong"
 *   music.list      — the folders ("name/") then the tracks in /data/media/music,
 *                     or the tracks in one folder ({"folder": "..."})
 *   music.play      — play one ({"name": "...", "folder": optional}), then
 *                     the ones after it in that folder
 *   play_pause      — pause current playback (real pause, byte-offset held)
 *   play_resume     — resume from where pause held
 *   play_next, play_previous — the track after or before, in its folder
 *   play_stop       — stop playback entirely
 *   memo.list       — [{name, secs}] in /data/media/memos, newest first
 *   memo.record     — stops playing, records a new memo; returns its name
 *   memo.play       — play one ({"name": "..."})
 *   memo.delete     — delete one ({"name": "..."})
 *   record_stop     — stop recording and finalise the WAV header
 *   volume          — set master volume ({"volume": 0–100})
 *   status          — returns
 *     { "playing": bool, "paused": bool, "recording": bool,
 *       "elapsed_ms": int, "length_ms": int (0: not known), "record_ms": int,
 *       "level": the loudest recorded since last asked (0–100), "volume": int,
 *       "dir": "music"|"memos"|"", "folder": its folder in music or "",
 *       "name": the track, "error": "" or why
 *       playing stopped early, e.g. "NO EARPHONES" }
 */

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#include "ipc_dispatch.h"
#include "cJSON.h"
#include "audio_alsa.h"

/* Mirror of audio_alsa.c's dlog. Defined separately here so dispatch can log
   every incoming IPC call to /var/log/blackhand/audio.log without needing to expose
   the static log handle. Different FILE* than the engine — they're both
   appending, and FAT32 writes are line-buffered with fflush, so interleaving
   is fine. */
static FILE *g_dispatch_log = NULL;
static pthread_mutex_t g_dispatch_lock = PTHREAD_MUTEX_INITIALIZER;
static void ipclog(const char *line) {
    pthread_mutex_lock(&g_dispatch_lock);
    if (!g_dispatch_log) {
        mkdir("/var/log/blackhand", 0755);
        g_dispatch_log = fopen("/var/log/blackhand/audio.log", "a");
    }
    if (g_dispatch_log) {
        time_t now = time(NULL);
        struct tm tmv; localtime_r(&now, &tmv);
        char ts[32]; strftime(ts, sizeof(ts), "%H:%M:%S", &tmv);
        fprintf(g_dispatch_log, "[%s] IPC %s\n", ts, line);
        fflush(g_dispatch_log);
    }
    pthread_mutex_unlock(&g_dispatch_lock);
}

static void handle_ping(int fd, cJSON *req);
static void handle_music_list(int fd, cJSON *req);
static void handle_music_play(int fd, cJSON *req);
static void handle_play_pause(int fd, cJSON *req);
static void handle_play_resume(int fd, cJSON *req);
static void handle_play_stop(int fd, cJSON *req);
static void handle_play_next(int fd, cJSON *req);
static void handle_play_previous(int fd, cJSON *req);
static void handle_memo_list(int fd, cJSON *req);
static void handle_memo_record(int fd, cJSON *req);
static void handle_memo_play(int fd, cJSON *req);
static void handle_memo_delete(int fd, cJSON *req);
static void handle_record_stop(int fd, cJSON *req);
static void handle_volume(int fd, cJSON *req);
static void handle_status(int fd, cJSON *req);

struct handler {
    const char *method;
    void (*fn)(int, cJSON *);
};

static struct handler table[] = {
    {"ping",          handle_ping},
    {"music.list",    handle_music_list},
    {"music.play",    handle_music_play},
    {"play_pause",    handle_play_pause},
    {"play_resume",   handle_play_resume},
    {"play_stop",     handle_play_stop},
    {"play_next",     handle_play_next},
    {"play_previous", handle_play_previous},
    {"memo.list",     handle_memo_list},
    {"memo.record",   handle_memo_record},
    {"memo.play",     handle_memo_play},
    {"memo.delete",   handle_memo_delete},
    {"record_stop",   handle_record_stop},
    {"volume",        handle_volume},
    {"status",        handle_status},
    {NULL, NULL}
};

static void send_result(int fd, cJSON *req, const char *result_str)
{
    cJSON *id_item = cJSON_GetObjectItem(req, "id");
    if (!id_item || !cJSON_IsNumber(id_item)) {
        send_error(fd, "invalid id");
        return;
    }
    int id = id_item->valueint;
    cJSON *res = cJSON_CreateObject();
    cJSON_AddStringToObject(res, "jsonrpc", "2.0");
    cJSON_AddStringToObject(res, "result", result_str);
    cJSON_AddNumberToObject(res, "id", id);
    char *str = cJSON_PrintUnformatted(res);
    if (str) { send_msg(fd, str); free(str); }
    cJSON_Delete(res);
}

static void send_result_json(int fd, cJSON *req, cJSON *result_obj)
{
    cJSON *id_item = cJSON_GetObjectItem(req, "id");
    if (!id_item || !cJSON_IsNumber(id_item)) {
        send_error(fd, "invalid id");
        return;
    }
    int id = id_item->valueint;
    cJSON *res = cJSON_CreateObject();
    cJSON_AddStringToObject(res, "jsonrpc", "2.0");
    cJSON_AddItemToObject(res, "result", result_obj);
    cJSON_AddNumberToObject(res, "id", id);
    char *str = cJSON_PrintUnformatted(res);
    if (str) { send_msg(fd, str); free(str); }
    cJSON_Delete(res);
}

void dispatch(int fd, cJSON *req)
{
    cJSON *version_item = cJSON_GetObjectItem(req, "jsonrpc");
    if (!version_item || !cJSON_IsString(version_item) ||
        strcmp(version_item->valuestring, "2.0") != 0) {
        send_error(fd, "invalid or missing jsonrpc version");
        return;
    }

    cJSON *id = cJSON_GetObjectItem(req, "id");
    if (!id || !cJSON_IsNumber(id)) {
        send_error(fd, "missing or invalid id");
        return;
    }

    cJSON *method_item = cJSON_GetObjectItem(req, "method");
    if (!method_item || !cJSON_IsString(method_item)) {
        send_error(fd, "missing method");
        return;
    }

    const char *method = method_item->valuestring;

    /* Log every method except status (which fires at 30 Hz from the UI tick
       and would drown out everything else). For methods with a string
       param, include it so the log line is meaningful on its own. */
    if (strcmp(method, "status") != 0) {
        cJSON *params = cJSON_GetObjectItem(req, "params");
        cJSON *file_item = params ? cJSON_GetObjectItem(params, "name") : NULL;
        cJSON *vol_item  = params ? cJSON_GetObjectItem(params, "volume") : NULL;
        char line[256];
        if (file_item && cJSON_IsString(file_item)) {
            snprintf(line, sizeof(line), "%s name=%s", method, file_item->valuestring);
        } else if (vol_item && cJSON_IsNumber(vol_item)) {
            snprintf(line, sizeof(line), "%s volume=%d", method, vol_item->valueint);
        } else {
            snprintf(line, sizeof(line), "%s", method);
        }
        ipclog(line);
    }

    for (int i = 0; table[i].method != NULL; i++) {
        if (strcmp(table[i].method, method) == 0) {
            table[i].fn(fd, req);
            return;
        }
    }
    ipclog("UNKNOWN method");
    send_error(fd, "unknown method");
}

void send_error(int fd, const char *message)
{
    cJSON *res = cJSON_CreateObject();
    cJSON_AddStringToObject(res, "error", message);
    char *str = cJSON_PrintUnformatted(res);
    if (str) { send_msg(fd, str); free(str); }
    cJSON_Delete(res);
}

/* ── handlers ── */

static void handle_ping(int fd, cJSON *req) {
    send_result(fd, req, "pong");
}

static const char *param_string(cJSON *req, const char *key) {
    cJSON *params = cJSON_GetObjectItem(req, "params");
    if (!params || !cJSON_IsObject(params)) return NULL;
    cJSON *item = cJSON_GetObjectItem(params, key);
    if (!item || !cJSON_IsString(item)) return NULL;
    return item->valuestring;
}

static int param_int(cJSON *req, const char *key, int *out) {
    cJSON *params = cJSON_GetObjectItem(req, "params");
    if (!params || !cJSON_IsObject(params)) return -1;
    cJSON *item = cJSON_GetObjectItem(params, key);
    if (!item || !cJSON_IsNumber(item)) return -1;
    *out = item->valueint;
    return 0;
}

/* Folders ("name/") first, then by name. */
static int by_name(const void *a, const void *b) {
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    int fx = x[strlen(x) - 1] == '/', fy = y[strlen(y) - 1] == '/';
    return fx != fy ? fy - fx : strcmp(x, y);
}

/* Names of the tracks in dir, and with `folders` its folders as "name/",
   sorted, at most `max`. */
static cJSON *list_tracks(const char *dir, int max, int folders) {
    char *names[max];
    char folder[TRACK_NAME_MAX + 1];
    int n = 0;
    DIR *d = opendir(dir);
    struct dirent *e;

    while (d && n < max && (e = readdir(d))) {
        if (audio_is_track(e->d_name)) {
            if ((names[n] = strdup(e->d_name))) n++;
        } else if (folders && audio_is_folder(e->d_name)) {
            snprintf(folder, sizeof(folder), "%.*s/", TRACK_NAME_MAX - 1, e->d_name);
            if ((names[n] = strdup(folder))) n++;
        }
    }
    if (d) closedir(d);
    qsort(names, n, sizeof(names[0]), by_name);
    cJSON *list = cJSON_CreateArray();
    for (int i = 0; i < n; i++) {
        cJSON_AddItemToArray(list, cJSON_CreateString(names[i]));
        free(names[i]);
    }
    return list;
}

/* 150 names of at most 120 bytes fit one reply. The folder is made again
   after a factory wipe, so music can be copied in. */
static void handle_music_list(int fd, cJSON *req) {
    const char *folder = param_string(req, "folder");
    char dir[sizeof(MUSIC_DIR) + TRACK_NAME_MAX + 1];
    mkdir(MEDIA_DIR, 0700);
    mkdir(MUSIC_DIR, 0700);
    if (folder && !audio_is_folder(folder)) { send_error(fd, "bad folder"); return; }
    snprintf(dir, sizeof(dir), "%s%s%s", MUSIC_DIR, folder ? "/" : "", folder ? folder : "");
    send_result_json(fd, req, list_tracks(dir, 150, !folder));
}

static void handle_music_play(int fd, cJSON *req) {
    const char *name = param_string(req, "name"), *folder = param_string(req, "folder");
    char dir[sizeof(MUSIC_DIR) + TRACK_NAME_MAX + 1];
    if (!audio_is_track(name)) { send_error(fd, "bad name"); return; }
    if (folder && !audio_is_folder(folder)) { send_error(fd, "bad folder"); return; }
    if (audio_is_recording()) { send_error(fd, "recording"); return; }
    snprintf(dir, sizeof(dir), "%s%s%s", MUSIC_DIR, folder ? "/" : "", folder ? folder : "");
    if (audio_play(dir, name) < 0) { send_error(fd, "no earphones"); return; }
    send_result(fd, req, "ok");
}

static void handle_play_pause(int fd, cJSON *req) {
    if (audio_play_pause() < 0) {
        send_error(fd, "not playing");
        return;
    }
    send_result(fd, req, "ok");
}

static void handle_play_resume(int fd, cJSON *req) {
    if (audio_play_resume() < 0) {
        send_error(fd, "not paused");
        return;
    }
    send_result(fd, req, "ok");
}

static void handle_play_stop(int fd, cJSON *req) {
    audio_play_stop();
    send_result(fd, req, "ok");
}

static void handle_play_next(int fd, cJSON *req) {
    audio_play_skip(1);
    send_result(fd, req, "ok");
}

static void handle_play_previous(int fd, cJSON *req) {
    audio_play_skip(-1);
    send_result(fd, req, "ok");
}

/* Length from the header's rate and the file's size, so a memo cut off by
   power loss (its header still says 0 bytes) shows its real length. */
static int memo_secs(const char *name) {
    char path[sizeof(MEMOS_DIR) + TRACK_NAME_MAX + 8];
    unsigned char h[44];
    struct stat st;
    snprintf(path, sizeof(path), "%s/%s", MEMOS_DIR, name);
    FILE *f = fopen(path, "rb");
    int ok = f && fread(h, 1, 44, f) == 44 && fstat(fileno(f), &st) == 0;
    if (f) fclose(f);
    if (!ok) return 0;
    uint32_t byte_rate = h[28] | h[29] << 8 | h[30] << 16 | (uint32_t)h[31] << 24;
    return byte_rate ? (int)((st.st_size - 44) / byte_rate) : 0;
}

/* 100 memos fit one reply easily: their names are dates. */
static void handle_memo_list(int fd, cJSON *req) {
    cJSON *names = list_tracks(MEMOS_DIR, 100, 0), *n;
    cJSON *list = cJSON_CreateArray();
    cJSON_ArrayForEach(n, names) {   /* names are dates: the newest is last */
        cJSON *m = cJSON_CreateObject();
        cJSON_AddStringToObject(m, "name", n->valuestring);
        cJSON_AddNumberToObject(m, "secs", memo_secs(n->valuestring));
        cJSON_InsertItemInArray(list, 0, m);
    }
    cJSON_Delete(names);
    send_result_json(fd, req, list);
}

/* Named by the local time it starts, e.g. 2026-12-12_14-05-33.wav. The
   earphones can't play and record at once: playing stops. */
static void handle_memo_record(int fd, cJSON *req) {
    char name[32], path[sizeof(MEMOS_DIR) + 40];
    time_t t = time(NULL);
    struct tm tm;
    tzset();   /* the time zone may have been changed since */
    do {   /* a memo already has this second (two quick ones): the next free one */
        localtime_r(&t, &tm);
        strftime(name, sizeof(name), "%Y-%m-%d_%H-%M-%S.wav", &tm);
        snprintf(path, sizeof(path), "%s/%s", MEMOS_DIR, name);
        t++;
    } while (access(path, F_OK) == 0);
    audio_play_stop();
    mkdir(MEDIA_DIR, 0700);
    mkdir(MEMOS_DIR, 0700);
    if (audio_record_start(path) < 0) { send_error(fd, "no microphone"); return; }
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "name", name);
    send_result_json(fd, req, r);
}

static void handle_memo_play(int fd, cJSON *req) {
    const char *name = param_string(req, "name");
    if (!audio_is_track(name)) { send_error(fd, "bad name"); return; }
    if (audio_is_recording()) { send_error(fd, "recording"); return; }
    if (audio_play(MEMOS_DIR, name) < 0) { send_error(fd, "no earphones"); return; }
    send_result(fd, req, "ok");
}

static void handle_memo_delete(int fd, cJSON *req) {
    const char *name = param_string(req, "name");
    char path[sizeof(MEMOS_DIR) + TRACK_NAME_MAX + 8], dir[8], folder[TRACK_NAME_MAX + 1],
         playing[TRACK_NAME_MAX + 1], error[32];
    if (!audio_is_track(name)) { send_error(fd, "bad name"); return; }
    if (audio_is_recording()) { send_error(fd, "recording"); return; }
    audio_play_track(dir, sizeof(dir), folder, sizeof(folder), playing, sizeof(playing), error, sizeof(error));
    if (!strcmp(dir, "memos") && !strcmp(playing, name)) audio_play_stop();
    snprintf(path, sizeof(path), "%s/%s", MEMOS_DIR, name);
    if (unlink(path) != 0) { send_error(fd, "delete failed"); return; }
    send_result(fd, req, "ok");
}

static void handle_record_stop(int fd, cJSON *req) {
    if (audio_record_stop() != 0) { send_error(fd, "recording incomplete"); return; }
    send_result(fd, req, "ok");
}

static void handle_volume(int fd, cJSON *req) {
    int v;
    if (param_int(req, "volume", &v) != 0) {
        send_error(fd, "missing 'volume' param");
        return;
    }
    if (v < 0 || v > 100) {
        send_error(fd, "volume must be 0-100");
        return;
    }
    audio_set_volume(v);
    send_result(fd, req, "ok");
}

static void handle_status(int fd, cJSON *req) {
    cJSON *s = cJSON_CreateObject();
    cJSON_AddBoolToObject  (s, "playing",    audio_is_playing());
    cJSON_AddBoolToObject  (s, "paused",     audio_is_paused());
    cJSON_AddBoolToObject  (s, "recording",  audio_is_recording());
    cJSON_AddBoolToObject  (s, "record_error", audio_record_error());
    cJSON_AddNumberToObject(s, "elapsed_ms", audio_play_elapsed_ms());
    cJSON_AddNumberToObject(s, "length_ms",  audio_play_length_ms());
    cJSON_AddNumberToObject(s, "record_ms",  audio_record_elapsed_ms());
    cJSON_AddNumberToObject(s, "level",      audio_record_level());
    cJSON_AddNumberToObject(s, "volume",     audio_get_volume());
    char dir[8], folder[TRACK_NAME_MAX + 1], name[TRACK_NAME_MAX + 1], error[32];
    audio_play_track(dir, sizeof(dir), folder, sizeof(folder), name, sizeof(name), error, sizeof(error));
    cJSON_AddStringToObject(s, "dir", dir);
    cJSON_AddStringToObject(s, "folder", folder);
    cJSON_AddStringToObject(s, "name", name);
    cJSON_AddStringToObject(s, "error", error);
    send_result_json(fd, req, s);
}

