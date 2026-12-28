#include "wifi_service.h"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include "../ui.h"
#include "ipc.h"

#ifndef WPA_SOCK
#define WPA_SOCK "/run/wpa_supplicant/wlan0"
#endif
#define JOIN_MS  25000
#define OPEN_KEY "open"      /* stored for a network with no password */

static int s_off, s_failed;
static struct { int id, added; char hex[65], key[65]; int64_t until; } s_join = { .id = -1 };

/* One command and its answer. -1 when there is none, or it is FAIL. */
static int wpa(char *reply, size_t size, const char *cmd) {
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    struct timeval limit = { .tv_sec = 1 };
    ssize_t n = -1;
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
    /* Bound to a name the kernel picks, for the answer to come back to. */
    if (bind(fd, (struct sockaddr *)&a, sizeof(sa_family_t)) == 0) {
        snprintf(a.sun_path, sizeof(a.sun_path), "%s", WPA_SOCK);
        if (connect(fd, (struct sockaddr *)&a, sizeof(a)) == 0 && send(fd, cmd, strlen(cmd), 0) > 0)
            n = recv(fd, reply, size - 1, 0);
    }
    close(fd);
    if (n < 0) return -1;
    reply[n] = '\0';
    return strncmp(reply, "FAIL", 4) ? 0 : -1;
}

static int set_network(int id, const char *key, const char *value) {
    char cmd[128], reply[16];
    snprintf(cmd, sizeof(cmd), "SET_NETWORK %d %s %s", id, key, value);
    int rc = wpa(reply, sizeof(reply), cmd);
    OPENSSL_cleanse(cmd, sizeof(cmd));
    return rc;
}

static int network(const char *verb, int id) {
    char cmd[40], reply[16];
    if (id < 0) snprintf(cmd, sizeof(cmd), "%s all", verb);
    else snprintf(cmd, sizeof(cmd), "%s %d", verb, id);
    return wpa(reply, sizeof(reply), cmd);
}

/* wpa_supplicant writes a name's odd bytes as \xNN, \", \\, \n, \t, \r, \e. */
static void name_to_hex(const char *s, char hex[65]) {
    static const char from[] = "ntre", to[] = "\n\t\r\033";
    size_t n = 0;
    while (*s && n < 32) {
        unsigned c = (unsigned char)*s++;
        if (c == '\\' && *s) {
            const char *p = strchr(from, *s);
            unsigned v;
            if (*s == 'x' && sscanf(s + 1, "%2x", &v) == 1) { c = v; s += 3; }
            else { c = p ? (unsigned char)to[p - from] : (unsigned char)*s; s++; }
        }
        snprintf(hex + 2 * n++, 3, "%02x", c);
    }
    hex[2 * n] = '\0';
}

static size_t hex_to_name(const char *hex, char name[33]) {
    size_t n = 0;
    unsigned v;
    while (n < 32 && sscanf(hex + 2 * n, "%2x", &v) == 1) name[n++] = (char)v;
    name[n] = '\0';
    return n;
}

/* The id of a network wpa_supplicant knows, -1 if none. By name (any if
 * NULL); `mine`: only those given to it here. */
static int find_network(const char *hex, int mine) {
    char list[4096], h[65], cmd[40], tag[32];
    char *save = NULL;
    if (wpa(list, sizeof(list), "LIST_NETWORKS") != 0) return -1;
    strtok_r(list, "\n", &save);   /* the column names */
    for (char *line; (line = strtok_r(NULL, "\n", &save));) {
        char *name = strchr(line, '\t'), *end = name ? strchr(name + 1, '\t') : NULL;
        if (!end) continue;
        *end = '\0';
        name_to_hex(name + 1, h);
        if (hex && strcmp(h, hex)) continue;
        if (mine) {
            snprintf(cmd, sizeof(cmd), "GET_NETWORK %d id_str", atoi(line));
            if (wpa(tag, sizeof(tag), cmd) != 0 || strcmp(tag, "\"phone\"")) continue;
        }
        return atoi(line);
    }
    return -1;
}

static int add_network(const char *hex, const char *key) {
    char reply[32];
    if (wpa(reply, sizeof(reply), "ADD_NETWORK") != 0) return -1;
    int id = atoi(reply), open = !strcmp(key, OPEN_KEY);
    /* As in tier 1's post-build.sh. */
    if (set_network(id, "ssid", hex) || set_network(id, "id_str", "\"phone\"") ||
        (open ? set_network(id, "key_mgmt", "NONE")
              : set_network(id, "key_mgmt", "WPA-PSK") || set_network(id, "psk", key) ||
                set_network(id, "proto", "RSN") || set_network(id, "pairwise", "CCMP") ||
                set_network(id, "group", "CCMP") || set_network(id, "ieee80211w", "1"))) {
        network("REMOVE_NETWORK", id);
        return -1;
    }
    return id;
}

/* ── the networks kept in storage ── */

static cJSON *saved_networks(void) {
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "group", "connectivity");
    return ipc_call("storage", "settings.get", p, NULL);
}

/* The group has other settings too: a network's name is hex, its key a string. */
static int is_network(const cJSON *item) {
    size_t n = item->string ? strlen(item->string) : 0;
    return cJSON_IsString(item) && n >= 2 && n <= 64 && n % 2 == 0 &&
           strspn(item->string, "0123456789abcdef") == n;
}

static int save_network(const char *hex, const char *key) {
    cJSON *p = cJSON_CreateObject();
    int error;
    cJSON_AddStringToObject(p, "group", "connectivity");
    cJSON_AddStringToObject(p, "key", hex);
    cJSON_AddItemToObject(p, "value", key ? cJSON_CreateString(key) : cJSON_CreateNull());
    cJSON_Delete(ipc_call("storage", "settings.set", p, &error));
    return error == IPC_OK ? 0 : -1;
}

static int give_saved(void) {
    cJSON *all = saved_networks(), *n;
    if (!all) return -1;
    cJSON_ArrayForEach(n, all)
        if (is_network(n) && find_network(n->string, 1) < 0) {
            int id = add_network(n->string, n->valuestring);
            if (id >= 0) network("ENABLE_NETWORK", id);
        }
    cJSON_Delete(all);
    return 0;
}

/* ── joining ── */

static void join_done(int ok) {
    if (ok) {
        if (s_join.added && save_network(s_join.hex, s_join.key) != 0)
            fprintf(stderr, "wifi: joined, but the network was not saved\n");
    } else if (s_join.added) {
        network("REMOVE_NETWORK", s_join.id);
    }
    network("ENABLE_NETWORK", -1);   /* selecting one had disabled the others */
    OPENSSL_cleanse(s_join.key, sizeof(s_join.key));
    s_failed = !ok;
    s_join.id = -1;
}

static void watch_join(void) {
    char reply[4096], line[24];
    snprintf(line, sizeof(line), "\nid=%d\n", s_join.id);
    if (wpa(reply, sizeof(reply), "STATUS") == 0 && strstr(reply, line) &&
        strstr(reply, "wpa_state=COMPLETED")) {
        join_done(1);
        return;
    }
    /* A wrong password shows as the network being put aside for a while. */
    int refused = 0;
    snprintf(line, sizeof(line), "\n%d\t", s_join.id);
    if (wpa(reply, sizeof(reply), "LIST_NETWORKS") == 0) {
        char *mine = strstr(reply, line);
        if (mine) {
            mine[1 + strcspn(mine + 1, "\n")] = '\0';
            refused = strstr(mine, "[TEMP-DISABLED]") != NULL;
        }
    }
    if (refused || bh_now_ms() >= s_join.until) join_done(0);
}

int wifi_join(const wifi_net_t *net, const char *password) {
    char name[33];
    unsigned char psk[32];
    s_failed = 0;
    s_off = 0;
    snprintf(s_join.hex, sizeof(s_join.hex), "%s", net->hex);
    s_join.added = password || !net->known;
    if (!s_join.added) {
        int mine = find_network(net->hex, 1);
        s_join.id = mine >= 0 ? mine : find_network(net->hex, 0);
    } else {
        snprintf(s_join.key, sizeof(s_join.key), "%s", OPEN_KEY);
        if (password) {
            size_t n = hex_to_name(net->hex, name);
            if (!PKCS5_PBKDF2_HMAC_SHA1(password, (int)strlen(password), (unsigned char *)name, (int)n,
                                        4096, sizeof(psk), psk)) return -1;
            for (int i = 0; i < 32; i++) snprintf(s_join.key + 2 * i, 3, "%02x", psk[i]);
            OPENSSL_cleanse(psk, sizeof(psk));
            int old = find_network(net->hex, 1);   /* its password changed */
            if (old >= 0) network("REMOVE_NETWORK", old);
        }
        s_join.id = add_network(net->hex, s_join.key);
    }
    s_join.until = bh_now_ms() + JOIN_MS;
    if (s_join.id >= 0 && network("SELECT_NETWORK", s_join.id) == 0) return 0;
    if (s_join.id >= 0) join_done(0);
    s_failed = 1;
    return -1;
}

int wifi_forget(const char *hex) {
    if (save_network(hex, NULL) != 0) return -1;
    int id = find_network(hex, 1);
    if (id >= 0) network("REMOVE_NETWORK", id);
    return 0;
}

/* After storage.wipe: wpa_supplicant forgets them too. */
int wifi_wipe(void) {
    for (int id; (id = find_network(NULL, 1)) >= 0;)
        if (network("REMOVE_NETWORK", id) != 0) return -1;
    return 0;
}

void wifi_power(int on) {
    char reply[16];
    if (s_join.id >= 0) join_done(0);
    s_failed = 0;
    if (wpa(reply, sizeof(reply), on ? "RECONNECT" : "DISCONNECT") == 0) s_off = !on;
}

/* ── what the screen shows ── */

wifi_status_t wifi_status(void) {
    char reply[4096], name[160] = "", state[32] = "";
    wifi_status_t s = { .joining = s_join.id >= 0, .failed = s_failed };
    char *save = NULL;
    if (wpa(reply, sizeof(reply), "STATUS") != 0) return s;
    s.up = 1;
    s.on = !s_off;
    for (char *l = strtok_r(reply, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
        if (!strncmp(l, "ssid=", 5)) snprintf(name, sizeof(name), "%s", l + 5);
        if (!strncmp(l, "wpa_state=", 10)) snprintf(state, sizeof(state), "%s", l + 10);
        if (!strncmp(l, "ip_address=", 11)) snprintf(s.ip, sizeof(s.ip), "%.15s", l + 11);
    }
    s.connected = !strcmp(state, "COMPLETED");
    if (s.connected) name_to_hex(name, s.hex);
    return s;
}

void wifi_scan(void) {
    char reply[32];
    if (!s_off && s_join.id < 0) wpa(reply, sizeof(reply), "SCAN");   /* FAIL-BUSY: one is running */
}

static int by_signal(const void *a, const void *b) {
    return ((const wifi_net_t *)b)->dbm - ((const wifi_net_t *)a)->dbm;
}

int wifi_networks(wifi_net_t *out) {
    static char reply[16384];
    char *save = NULL;
    int n = 0;
    if (wpa(reply, sizeof(reply), "SCAN_RESULTS") != 0) return 0;
    cJSON *saved = saved_networks();
    strtok_r(reply, "\n", &save);   /* the column names */
    for (char *l; (l = strtok_r(NULL, "\n", &save));) {   /* bssid, frequency, dBm, flags, name */
        char *f[5] = { l };
        int i = 1;
        while (i < 5 && (f[i] = strchr(f[i - 1], '\t'))) *f[i++]++ = '\0';
        wifi_net_t w = { 0 };
        if (i == 5) name_to_hex(f[4], w.hex);
        if (!w.hex[0] || !strncmp(w.hex, "00", 2)) continue;   /* a hidden one */
        w.dbm = atoi(f[2]);
        int same = 0;
        while (same < n && strcmp(out[same].hex, w.hex)) same++;
        if (same < n) {   /* the same network from another transmitter */
            if (w.dbm > out[same].dbm) out[same].dbm = w.dbm;
            continue;
        }
        if (n == WIFI_NETS_MAX) continue;
        hex_to_name(w.hex, w.name);
        w.kind = strstr(f[3], "WPA2-PSK") ? WIFI_WPA2
               : strstr(f[3], "WPA") || strstr(f[3], "WEP") || strstr(f[3], "OWE") || strstr(f[3], "RSN")
                 ? WIFI_OTHER : WIFI_OPEN;
        w.saved = cJSON_IsString(cJSON_GetObjectItem(saved, w.hex));
        w.known = w.saved || find_network(w.hex, 0) >= 0;
        out[n++] = w;
    }
    cJSON_Delete(saved);
    qsort(out, (size_t)n, sizeof(out[0]), by_signal);
    return n;
}

/* Once a second: a wpa_supplicant that just started gets the saved networks,
 * and a join is followed to its end, whatever screen is open. */
void wifi_tick(void) {
    static int64_t next_ms, seen_ms;
    static int given;
    struct stat st;
    if (bh_now_ms() < next_ms) return;
    next_ms = bh_now_ms() + 1000;
    if (stat(WPA_SOCK, &st) != 0) return;
    int64_t made_ms = (int64_t)st.st_mtim.tv_sec * 1000 + st.st_mtim.tv_nsec / 1000000;
    if (made_ms != seen_ms) {
        seen_ms = made_ms;
        given = s_off = 0;
        s_join.id = -1;
    }
    if (!given) given = give_saved() == 0;
    if (s_join.id >= 0) watch_join();
}
