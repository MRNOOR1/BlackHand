/* phone.c: see phone.h. Also gives the status strip its signal bars. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "ipc.h"
#include "phone.h"
#include "platform/hardware.h"

static phone_status_t s;
static int64_t s_polled_ms = -1000000;

phone_contact_t phone_contacts[CONTACTS_MAX];
int phone_contacts_n;

int phone_in_call(void) { return strcmp(s.state, "idle") != 0 && s.state[0]; }

static void str(char *out, size_t size, cJSON *obj, const char *key) {
    const char *v = cJSON_GetStringValue(cJSON_GetObjectItem(obj, key));
    snprintf(out, size, "%s", v ? v : "");
}

void phone_status_now(void) {
    cJSON *r = ipc_call("modem", "status", NULL, NULL), *c = cJSON_GetObjectItem(r, "call");
    int was_in_call = phone_in_call(), was_seconds = s.seconds;

    s.reachable = r != NULL;
    s.present = cJSON_IsTrue(cJSON_GetObjectItem(r, "present"));
    s.registered = cJSON_IsTrue(cJSON_GetObjectItem(r, "registered"));
    s.bars = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(r, "signal"));
    str(s.sim, sizeof(s.sim), r, "sim");
    str(s.op, sizeof(s.op), r, "operator");
    str(s.state, sizeof(s.state), c, "state");
    if (!s.state[0]) snprintf(s.state, sizeof(s.state), "idle");
    str(s.number, sizeof(s.number), c, "number");
    s.incoming = cJSON_IsTrue(cJSON_GetObjectItem(c, "incoming"));
    s.seconds = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(c, "seconds"));
    s.muted = cJSON_IsTrue(cJSON_GetObjectItem(c, "muted"));
    s.speaker = cJSON_IsTrue(cJSON_GetObjectItem(c, "speaker"));
    s.sms_queued = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(r, "sms_queued"));
    str(s.sms_error, sizeof(s.sms_error), r, "sms_error");
    cJSON_Delete(r);
    s_polled_ms = bh_now_ms();

    if (!was_in_call && phone_in_call()) {
        s.calls++;
        phone_contacts_load();   /* who is it */
    }
    if (was_in_call && !phone_in_call()) {
        s.ended_secs = was_seconds;
        s.ended_until = bh_now_ms() + 3000;
    }
}

const phone_status_t *phone_status(void) {
    if (bh_now_ms() - s_polled_ms >= 1000) phone_status_now();
    return &s;
}

const char *phone_problem(void) {
    phone_status();
    if (!s.reachable) return "PHONE UNAVAILABLE";
    if (!s.present) return "NO MODEM";
    if (!strcmp(s.sim, "absent")) return "NO SIM";
    if (!strcmp(s.sim, "puk") || !strcmp(s.sim, "locked")) return "SIM LOCKED";
    if (!strcmp(s.sim, "pin")) return NULL;
    if (strcmp(s.sim, "ready")) return "STARTING";
    if (!s.registered) return "NO SERVICE";
    return NULL;
}

/* Replaces tier 4's "no signal" (a weak symbol there). */
cellular_status_t hardware_get_cellular(void) {
    phone_status();
    return (cellular_status_t){ .signal_bars = s.bars, .connected = s.present && s.registered };
}

int phone_same_number(const char *a, const char *b) {
    char da[32], db[32];
    size_t na = 0, nb = 0;
    for (; *a && na < sizeof(da) - 1; a++) if (*a >= '0' && *a <= '9') da[na++] = *a;
    for (; *b && nb < sizeof(db) - 1; b++) if (*b >= '0' && *b <= '9') db[nb++] = *b;
    if (na < 9 || nb < 9) return na == nb && !memcmp(da, db, na);
    return !memcmp(da + na - 9, db + nb - 9, 9);
}

const char *phone_name_of(const char *number) {
    for (int i = 0; number && number[0] && i < phone_contacts_n; i++)
        if (phone_same_number(number, phone_contacts[i].number)) return phone_contacts[i].name;
    return NULL;
}

static int by_name(const void *a, const void *b) {
    return strcasecmp(((const phone_contact_t *)a)->name, ((const phone_contact_t *)b)->name);
}

int phone_contacts_load(void) {
    cJSON *list = ipc_call("storage", "contacts.list", NULL, NULL), *c;
    phone_contacts_n = 0;
    cJSON_ArrayForEach(c, list) {
        const char *n = cJSON_GetStringValue(cJSON_GetObjectItem(c, "name"));
        const char *num = cJSON_GetStringValue(cJSON_GetObjectItem(c, "number"));
        if (!n || !num || phone_contacts_n == CONTACTS_MAX) continue;
        snprintf(phone_contacts[phone_contacts_n].name, sizeof(phone_contacts[0].name), "%s", n);
        snprintf(phone_contacts[phone_contacts_n++].number, sizeof(phone_contacts[0].number), "%s", num);
    }
    qsort(phone_contacts, (size_t)phone_contacts_n, sizeof(phone_contacts[0]), by_name);
    int ok = list != NULL;
    cJSON_Delete(list);
    return ok ? 0 : -1;
}

void phone_when(char *out, size_t size, double ts) {
    static const char *const months[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                         "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    time_t t = (time_t)ts, now = time(NULL);
    struct tm a, b;
    if (!localtime_r(&t, &a) || !localtime_r(&now, &b)) { snprintf(out, size, "?"); return; }
    if (a.tm_year == b.tm_year && a.tm_yday == b.tm_yday)
        snprintf(out, size, "%02d:%02d", a.tm_hour, a.tm_min);
    else
        snprintf(out, size, "%d %s", a.tm_mday, months[a.tm_mon]);
}
