/* The PIN service against the real storage daemon (argv[1]), with its data
 * and socket under build/. "After a restart" runs this binary again, as
 * "test_pin --verify PIN" or "test_pin --lockout PIN", so nothing is remembered
 * in memory. */
#include "pin_service.h"
#include "ipc.h"
#include <assert.h>
#include <openssl/evp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *self;

static pid_t start_storage(const char *bin)
{
    pid_t pid = fork();
    if (pid == 0) { execl(bin, bin, (char *)NULL); _exit(127); }
    for (int i = 0; i < 50 && access(IPC_RUN_DIR "/bh-storage.sock", F_OK) != 0; i++) usleep(100000);
    return pid;
}

static void stop_storage(pid_t pid)
{
    kill(pid, SIGTERM);
    waitpid(pid, NULL, 0);
    unlink(IPC_RUN_DIR "/bh-storage.sock");
}

/* 1 if a fresh process accepts `pin`. */
static int fresh_verify(const char *pin)
{
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "%s --verify %s", self, pin);
    return system(cmd) == 0;
}

/* 1 if a fresh process reports active lockout and rejects even valid `pin`. */
static int fresh_locked_out(const char *pin)
{
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "%s --lockout %s", self, pin);
    return system(cmd) == 0;
}

static char *security_file(void)
{
    static char buf[512];
    FILE *f = fopen(DATA_DIR "/settings/security.json", "r");
    buf[0] = '\0';
    if (f) { buf[fread(buf, 1, sizeof(buf) - 1, f)] = '\0'; fclose(f); }
    return buf;
}

static void set_security_pin(const char *value)
{
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "group", "security");
    cJSON_AddStringToObject(p, "key", "pin");
    cJSON_AddStringToObject(p, "value", value);
    int err;
    cJSON_Delete(ipc_call("storage", "settings.set", p, &err));
    assert(err == IPC_OK);
}

int main(int argc, char **argv)
{
    self = argv[0];
    if (argc == 3 && !strcmp(argv[1], "--verify")) {
        pin_service_init();
        return pin_service_verify(argv[2]) ? 0 : 1;
    }
    if (argc == 3 && !strcmp(argv[1], "--lockout")) {
        pin_service_init();
        return (pin_service_lockout_remaining_sec() > 0 && !pin_service_verify(argv[2])) ? 0 : 1;
    }

    /* Storage down: no PIN is accepted and nothing is written. */
    pin_service_init();
    assert(!pin_service_ready());
    assert(!pin_service_verify("0000"));
    assert(security_file()[0] == '\0');
    puts("  ok   storage down: nothing unlocks, nothing written");

    pid_t storage = start_storage(argv[1]);
    sleep(1);                                   /* the service retries once a second */
    assert(pin_service_ready());
    assert(pin_service_verify("0000"));
    assert(strstr(security_file(), "\"pin\":\"bhpin2:20000:"));
    puts("  ok   storage up with no PIN: the default 0000 is written, rounds stored");

    assert(pin_service_update("0000", "9876") == 0);
    assert(pin_service_verify("9876") && !pin_service_verify("0000"));
    assert(!strstr(security_file(), "9876"));
    puts("  ok   PIN changed; only its verifier is stored");

    assert(fresh_verify("9876") && !fresh_verify("0000"));
    puts("  ok   the PIN survives a restart");

    stop_storage(storage);
    assert(!fresh_verify("9876"));
    storage = start_storage(argv[1]);
    assert(strstr(security_file(), "bhpin2:"));
    puts("  ok   storage down at start: the real PIN is not replaced");

    /* An older verifier, "bhpin1:" at 600000 rounds, still unlocks, and is
     * saved in the current format the first time it does. */
    unsigned char salt[16] = {0}, hash[32];
    char old[105] = "bhpin1:", *p = old + 7;
    assert(PKCS5_PBKDF2_HMAC("4321", 4, salt, 16, 600000, EVP_sha256(), 32, hash) == 1);
    for (int i = 0; i < 16; i++) p += sprintf(p, "%02x", salt[i]);
    *p++ = ':';
    for (int i = 0; i < 32; i++) p += sprintf(p, "%02x", hash[i]);
    set_security_pin(old);
    assert(!fresh_verify("0000") && strstr(security_file(), "bhpin1:"));
    assert(fresh_verify("4321") && strstr(security_file(), "bhpin2:20000:"));
    assert(fresh_verify("4321"));
    puts("  ok   an older bhpin1 PIN unlocks and is upgraded to bhpin2");

    /* Success resets persisted fail_count to 0; >2 failures persist fail_count
     * and enforce a boot lockout window across restarts. */
    assert(strstr(security_file(), "\"fail_count\":0"));
    assert(!fresh_verify("0000"));
    assert(strstr(security_file(), "\"fail_count\":1"));
    assert(!fresh_verify("0000"));
    assert(strstr(security_file(), "\"fail_count\":2"));
    assert(fresh_verify("4321"));
    assert(strstr(security_file(), "\"fail_count\":0"));
    assert(!fresh_verify("0000"));
    assert(!fresh_verify("0000"));
    assert(!fresh_verify("0000"));
    assert(strstr(security_file(), "\"fail_count\":3"));
    assert(fresh_locked_out("4321"));
    puts("  ok   fail_count persists and enforces lockout across restarts");

    set_security_pin("garbage");
    assert(!fresh_verify("0000") && !fresh_verify("9876"));
    assert(strstr(security_file(), "garbage"));
    puts("  ok   an unreadable PIN unlocks nothing and is never overwritten");

    stop_storage(storage);
    puts("PASS: PIN in storage: default, change, restart, storage down, old format, lockout, corruption");
    return 0;
}
