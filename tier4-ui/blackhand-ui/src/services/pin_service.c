/* The PIN is kept in storage as a PBKDF2 verifier, never the PIN itself:
 * security.pin = "bhpin2:<rounds>:<salt hex>:<hash hex>". The older
 * "bhpin1:<salt>:<hash>" (600000 rounds) still unlocks and is saved in the
 * current form the first time it does. Storage may answer after
 * the UI starts. Until it has, no PIN is accepted (the phone stays locked),
 * and the default 0000 is written only when storage answers and has no PIN,
 * so a slow storage can never replace a real PIN. A value that doesn't parse
 * is never overwritten and nothing unlocks against it. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "pin_service.h"
#include "../ui.h"
#include "ipc.h"
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
/* 20000 rounds is about 95 ms on the CM4 (600000 was 2.8 s, and the UI
 * waits for it). A 4-digit PIN can't stand an offline attack at any count:
 * what stops guessing is the lockout below. */
#define PIN_ROUNDS 20000
#define PIN_ROUNDS_V1 600000
#define PIN_FREE_ATTEMPTS 2
#define PIN_LOCKOUT_STEP_S 5
#define PIN_LOCKOUT_MAX_S 60
#define PIN_MAX_FAIL_COUNT (PIN_FREE_ATTEMPTS + PIN_LOCKOUT_MAX_S / PIN_LOCKOUT_STEP_S)

static unsigned char s_salt[16], s_hash[32];
static int s_ready, s_fail_count, s_rounds;
static int64_t s_lockout_until_ms, s_next_load_ms;

static int valid_pin(const char *pin) {
    return pin && strlen(pin) == 4 && strspn(pin, "0123456789") == 4;
}
static int derive(const char *pin, const unsigned char *salt, int rounds, unsigned char *out) {
    return PKCS5_PBKDF2_HMAC(pin, 4, salt, 16, rounds, EVP_sha256(), 32, out) == 1 ? 0 : -1;
}
static void save_fail_count(int count) {
    cJSON *params = cJSON_CreateObject();
    cJSON_AddStringToObject(params, "group", "security");
    cJSON_AddStringToObject(params, "key", "fail_count");
    cJSON_AddNumberToObject(params, "value", count);
    cJSON_Delete(ipc_call("storage", "settings.set", params, NULL));
}
static int store_pin(const char *pin) {
    unsigned char salt[16], hash[32];
    if (!valid_pin(pin) || RAND_bytes(salt, sizeof(salt)) != 1 || derive(pin, salt, PIN_ROUNDS, hash) != 0) return -1;
    char text[16 + 32 + 1 + 64 + 1], *p = text + sprintf(text, "bhpin2:%d:", PIN_ROUNDS);
    for (size_t i = 0; i < sizeof(salt); i++) p += sprintf(p, "%02x", salt[i]);
    *p++ = ':';
    for (size_t i = 0; i < sizeof(hash); i++) p += sprintf(p, "%02x", hash[i]);
    cJSON *params = cJSON_CreateObject();
    cJSON_AddStringToObject(params, "group", "security");
    cJSON_AddStringToObject(params, "key", "pin");
    cJSON_AddStringToObject(params, "value", text);
    int err;
    cJSON_Delete(ipc_call("storage", "settings.set", params, &err));
    OPENSSL_cleanse(text, sizeof(text));
    if (err == IPC_OK) {
        memcpy(s_salt, salt, sizeof(salt)); memcpy(s_hash, hash, sizeof(hash));
        s_rounds = PIN_ROUNDS; s_ready = 1;
    }
    OPENSSL_cleanse(hash, sizeof(hash));
    return err == IPC_OK ? 0 : -1;
}
static int unhex(const char *s, unsigned char *out, size_t n) {
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        const char *a = strchr(digits, s[2*i]);
        const char *b = strchr(digits, s[2*i+1]);
        if (!s[2*i] || !s[2*i+1] || !a || !b) return -1;
        out[i] = (unsigned char)(((a - digits) << 4) | (b - digits));
    }
    return 0;
}
/* Tries storage at most once a second until it answers. */
static void load(void) {
    int64_t now = bh_now_ms();
    if (s_ready || now < s_next_load_ms) return;
    s_next_load_ms = now + 1000;
    cJSON *params = cJSON_CreateObject();
    cJSON_AddStringToObject(params, "group", "security");
    cJSON *security = ipc_call("storage", "settings.get", params, NULL);
    if (!security) return;                        /* storage down, or unreadable */
    cJSON *fc = cJSON_GetObjectItem(security, "fail_count");
    if (cJSON_IsNumber(fc)) {
        int val = fc->valueint;
        if (val < 0) val = 0;
        if (val > PIN_MAX_FAIL_COUNT) val = PIN_MAX_FAIL_COUNT;
        s_fail_count = val;
        if (s_fail_count > PIN_FREE_ATTEMPTS) {
            s_lockout_until_ms = now + (int64_t)(s_fail_count - PIN_FREE_ATTEMPTS) * PIN_LOCKOUT_STEP_S * 1000;
        }
    }
    cJSON *pin = cJSON_GetObjectItem(security, "pin");
    const char *v = cJSON_IsString(pin) ? pin->valuestring : NULL;
    char *rest = NULL;
    int rounds = 0;
    if (v && !strncmp(v, "bhpin2:", 7)) {
        long r = strtol(v + 7, &rest, 10);
        if (*rest == ':' && r >= 1000 && r <= 10000000) { rounds = (int)r; rest++; }
    } else if (v && !strncmp(v, "bhpin1:", 7)) {
        rounds = PIN_ROUNDS_V1;
        rest = (char *)v + 7;
    }
    if (!pin) store_pin("0000");                  /* storage answered: none yet */
    else if (rounds && strlen(rest) == 97 && rest[32] == ':' &&
             unhex(rest, s_salt, 16) == 0 && unhex(rest + 33, s_hash, 32) == 0) {
        s_rounds = rounds;
        s_ready = 1;
    } else fprintf(stderr, "pin_service: security.pin is unreadable, nothing unlocks\n");
    cJSON_Delete(security);
}
void pin_service_init(void) { load(); }
bool pin_service_ready(void) {
    load();
    return s_ready != 0;
}
bool pin_service_verify(const char *pin) {
    load();
    int64_t now = bh_now_ms();
    if (!s_ready || !valid_pin(pin) || now < s_lockout_until_ms) return false;
    unsigned char hash[32];
    int ok = derive(pin, s_salt, s_rounds, hash) == 0 && CRYPTO_memcmp(hash, s_hash, sizeof(hash)) == 0;
    OPENSSL_cleanse(hash, sizeof(hash));
    if (ok) {
        if (s_fail_count != 0) {
            s_fail_count = 0;
            save_fail_count(0);
        }
        s_lockout_until_ms = 0;
        if (s_rounds != PIN_ROUNDS) store_pin(pin);   /* upgrade an older verifier */
        return true;
    }
    if (s_fail_count < PIN_MAX_FAIL_COUNT) s_fail_count++;
    save_fail_count(s_fail_count);
    if (s_fail_count > PIN_FREE_ATTEMPTS)
        s_lockout_until_ms = now + (int64_t)(s_fail_count - PIN_FREE_ATTEMPTS) * PIN_LOCKOUT_STEP_S * 1000;
    return false;
}
int pin_service_lockout_remaining_sec(void) {
    load();
    int64_t now = bh_now_ms();
    if (now >= s_lockout_until_ms) return 0;
    return (int)((s_lockout_until_ms - now + 999) / 1000); /* round up */
}
void pin_format_failure(char *buf, size_t size) {
    if (!buf || size == 0) return;
    if (!pin_service_ready()) {
        snprintf(buf, size, "STORAGE UNAVAILABLE");
        return;
    }
    int lockout = pin_service_lockout_remaining_sec();
    if (lockout > 0) snprintf(buf, size, "LOCKED %ds", lockout);
    else             snprintf(buf, size, "WRONG PIN");
}
int pin_service_update(const char *old_pin, const char *new_pin) {
    if (!valid_pin(new_pin) || !pin_service_verify(old_pin)) return -1;
    return store_pin(new_pin);
}
/* After storage.wipe: back to the default PIN. */
int pin_service_reset(void) {
    int rc = store_pin("0000");
    if (rc == 0) { s_fail_count = 0; s_lockout_until_ms = 0; }
    return rc;
}
