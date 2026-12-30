/*
 * parse.c: see parse.h. Lines come from the modem: nothing here trusts a
 * field to be there or to fit.
 */
#include "parse.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int starts(const char *s, const char *prefix) {
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

int at_final(const char *line) {
    if (!strcmp(line, "OK")) return 1;
    if (!strcmp(line, "ERROR") || starts(line, "+CME ERROR") || starts(line, "+CMS ERROR")) return -1;
    return 0;
}

/* The quoted field starting at *p (after optional spaces) into out; moves p
 * past it and a following comma. */
static void quoted(const char **p, char *out, size_t size) {
    const char *s = *p, *e;
    size_t n;
    while (*s == ' ') s++;
    if (*s != '"') { if (size) out[0] = '\0'; return; }
    s++;
    e = strchr(s, '"');
    if (!e) e = s + strlen(s);
    n = (size_t)(e - s) < size ? (size_t)(e - s) : size - 1;
    memcpy(out, s, n);
    out[n] = '\0';
    *p = *e ? e + 1 : e;
    if (**p == ',') (*p)++;
}

int parse_clcc(const char *line, int *id, int *dir, int *state, int *mode,
               char *number, size_t size) {
    int mpty, used = 0;
    if (!starts(line, "+CLCC:")) return -1;
    if (sscanf(line + 6, " %d,%d,%d,%d,%d%n", id, dir, state, mode, &mpty, &used) != 5) return -1;
    const char *p = line + 6 + used;
    number[0] = '\0';
    if (*p == ',') { p++; quoted(&p, number, size); }
    return *dir < 0 || *dir > 1 || *state < 0 || *state > 5 ? -1 : 0;
}

int parse_csq_bars(const char *line) {
    int rssi, ber;
    if (sscanf(line, "+CSQ: %d,%d", &rssi, &ber) != 2 || rssi < 0 || rssi > 31) return 0;
    return rssi >= 20 ? 4 : rssi >= 15 ? 3 : rssi >= 10 ? 2 : rssi >= 2 ? 1 : 0;
}

int parse_creg(const char *line) {
    const char *colon = strchr(line, ':');
    int n, stat;
    if (!colon) return 0;
    /* A query answers "<n>,<stat>[,...]"; an unsolicited report "<stat>[,...]". */
    int got = sscanf(colon + 1, " %d,%d", &n, &stat);
    if (got < 1) return 0;
    if (got == 1) stat = n;
    return stat == 1 ? 1 : stat == 5 ? 2 : 0;
}

const char *parse_cpin(const char *line) {
    if (!starts(line, "+CPIN:")) return "locked";
    const char *v = line + 6;
    while (*v == ' ') v++;
    if (!strcmp(v, "READY")) return "ready";
    if (!strcmp(v, "SIM PIN")) return "pin";
    if (!strcmp(v, "SIM PUK")) return "puk";
    return "locked";
}

void parse_cops(const char *line, char *out, size_t size) {
    const char *p = strchr(line, ',');
    out[0] = '\0';
    if (!starts(line, "+COPS:") || !p || !(p = strchr(p + 1, ','))) return;
    p++;
    quoted(&p, out, size);
}

int parse_cmgl_index(const char *line) {
    int i;
    return starts(line, "+CMGL:") && sscanf(line + 6, " %d", &i) == 1 && i >= 0 ? i : -1;
}

int is_cmti(const char *line) { return starts(line, "+CMTI:"); }

int parse_gps(const char *line, gps_fix *fix) {
    double lat, lon, alt, knots;
    char ns, ew;
    if (sscanf(line, "+CGPSINFO: %lf,%c,%lf,%c,%*[^,],%*[^,],%lf,%lf", &lat, &ns, &lon, &ew, &alt, &knots) != 6) return -1;
    /* Written so that a NaN fails too. */
    if (!(lat >= 0 && lat <= 9000 && lon >= 0 && lon <= 18000 && knots >= 0 && knots < 2000 && alt > -1000 && alt < 100000) ||
        !strchr("NS", ns) || !strchr("EW", ew)) return -1;
    int lat_deg = (int)(lat / 100), lon_deg = (int)(lon / 100);
    double lat_min = lat - lat_deg * 100, lon_min = lon - lon_deg * 100;
    if (lat_min >= 60 || lon_min >= 60) return -1;
    fix->lat = (lat_deg + lat_min / 60) * (ns == 'S' ? -1 : 1);
    fix->lon = (lon_deg + lon_min / 60) * (ew == 'W' ? -1 : 1);
    fix->altitude = alt;
    fix->speed = knots * 1.852;
    return 0;
}

const char *call_outcome(int incoming, int was_active, int hung_up_by_us, const char *last_result) {
    if (was_active) return "answered";
    if (incoming) return hung_up_by_us ? "rejected" : "missed";
    if (hung_up_by_us) return "cancelled";
    if (last_result && !strcmp(last_result, "BUSY")) return "busy";
    if (last_result && !strcmp(last_result, "NO ANSWER")) return "no_answer";
    return "failed";
}
