/* The PIN is kept in storage as a PBKDF2 verifier, never the PIN itself:
 * security.pin = "bhpin1:<salt hex>:<hash hex>". Storage may answer after
 * the UI starts. Until it has, no PIN is accepted (the phone stays locked),
 * and the default 0000 is written only when storage answers and has no PIN,
 * so a slow storage can never replace a real PIN. A value that doesn't parse
 * is never overwritten and nothing unlocks against it. */
#define _POSIX_C_SOURCE 200809L
#include "pin_service.h"
#include "ipc.h"
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#define PIN_ROUNDS 600000
#define PIN_FREE_ATTEMPTS 2
#define PIN_LOCKOUT_STEP_S 5
#define PIN_LOCKOUT_MAX_S 60
static unsigned char s_salt[16], s_hash[32];
static int s_ready, s_fail_count;
static int64_t s_lockout_until_ms, s_next_load_ms;
static int64_t monotonic_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
static int valid_pin(const char *pin) {
    return pin && strlen(pin) == 4 && strspn(pin, "0123456789") == 4;
}
static int derive(const char *pin, const unsigned char *salt, unsigned char *out) {
    return PKCS5_PBKDF2_HMAC(pin, 4, salt, 16, PIN_ROUNDS, EVP_sha256(), 32, out) == 1 ? 0 : -1;
}
static int store_pin(const char *pin) {
    unsigned char salt[16], hash[32];
    if (!valid_pin(pin) || RAND_bytes(salt, sizeof(salt)) != 1 || derive(pin, salt, hash) != 0) return -1;
    char text[8 + 32 + 1 + 64 + 1] = "bhpin1:", *p = text + 7;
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
    if (err == IPC_OK) { memcpy(s_salt, salt, sizeof(salt)); memcpy(s_hash, hash, sizeof(hash)); s_ready = 1; }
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
    int64_t now = monotonic_ms();
    if (s_ready || now < s_next_load_ms) return;
    s_next_load_ms = now + 1000;
    cJSON *params = cJSON_CreateObject();
    cJSON_AddStringToObject(params, "group", "security");
    cJSON *security = ipc_call("storage", "settings.get", params, NULL);
    if (!security) return;                        /* storage down, or unreadable */
    cJSON *pin = cJSON_GetObjectItem(security, "pin");
    const char *v = cJSON_IsString(pin) ? pin->valuestring : NULL;
    if (!pin) store_pin("0000");                  /* storage answered: none yet */
    else if (v && strlen(v) == 104 && !strncmp(v, "bhpin1:", 7) && v[39] == ':' &&
             unhex(v + 7, s_salt, 16) == 0 && unhex(v + 40, s_hash, 32) == 0) s_ready = 1;
    else fprintf(stderr, "pin_service: security.pin is unreadable, nothing unlocks\n");
    cJSON_Delete(security);
}
void pin_service_init(void) { load(); }
bool pin_service_verify(const char *pin) {
    load();
    int64_t now = monotonic_ms();
    if (!s_ready || !valid_pin(pin) || now < s_lockout_until_ms) return false;
    unsigned char hash[32];
    int ok = derive(pin, s_salt, hash) == 0 && CRYPTO_memcmp(hash, s_hash, sizeof(hash)) == 0;
    OPENSSL_cleanse(hash, sizeof(hash));
    if (ok) { s_fail_count = 0; s_lockout_until_ms = 0; return true; }
    if (s_fail_count < PIN_FREE_ATTEMPTS + PIN_LOCKOUT_MAX_S / PIN_LOCKOUT_STEP_S) s_fail_count++;
    if (s_fail_count > PIN_FREE_ATTEMPTS)
        s_lockout_until_ms = now + (int64_t)(s_fail_count - PIN_FREE_ATTEMPTS) * PIN_LOCKOUT_STEP_S * 1000;
    return false;
}
int pin_service_lockout_remaining_sec(void) {
    int64_t now = monotonic_ms();
    if (now >= s_lockout_until_ms) return 0;
    return (int)((s_lockout_until_ms - now + 999) / 1000); /* round up */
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
