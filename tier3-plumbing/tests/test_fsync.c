/*
 * test_fsync.c — host durability test for blackhand-storage (T-025).
 * Spawns storage-fsync (compiled with -Wl,--wrap=fsync) and verifies fsync()
 * is called on NUMBERS_DIR when creating a new number dir, and on parent
 * directories after history.messages_delete_thread and draft.set clear ("").
 */
#include "ipc.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define SOCK_PATH  IPC_RUN_DIR "/bh-storage.sock"
#define FSYNC_LOG  IPC_RUN_DIR "/fsync.log"

static int failures;

#define CHECK(cond) do {                                                     \
    if (cond) { printf("  ok   %s\n", #cond); }                              \
    else { printf("  FAIL %s (line %d)\n", #cond, __LINE__); failures++; }   \
} while (0)

static void truncate_log(void)
{
    FILE *f = fopen(FSYNC_LOG, "w");
    if (f) fclose(f);
}

static int log_contains_line(const char *want)
{
    FILE *f = fopen(FSYNC_LOG, "r");
    char line[1024];
    size_t wlen = strlen(want);
    int found = 0;

    if (!f) return 0;
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (len == wlen && strcmp(line, want) == 0) {
            found = 1;
            break;
        }
    }
    fclose(f);
    return found;
}

static int wait_for_sock(void)
{
    struct stat st;
    struct timespec ts = { 0, 20000000L }; /* 20 ms */
    for (int i = 0; i < 150; i++) {
        if (lstat(SOCK_PATH, &st) == 0 && S_ISSOCK(st.st_mode))
            return 0;
        nanosleep(&ts, NULL);
    }
    return -1;
}

int main(void)
{
    printf("fsync directory durability (T-025):\n");

    mkdir(IPC_RUN_DIR, 0700);
    mkdir(DATA_DIR, 0700);
    unlink(SOCK_PATH);
    truncate_log();
    setenv("BH_FSYNC_LOG", FSYNC_LOG, 1);

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return 1;
    }
    if (pid == 0) {
        execl(STORAGE_BIN, STORAGE_BIN, (char *)NULL);
        _exit(127);
    }

    if (wait_for_sock() != 0) {
        fprintf(stderr, "storage-fsync failed to listen on %s\n", SOCK_PATH);
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
        return 1;
    }

    int err = 0;
    cJSON *p, *r;

    /* 1. Creating a new number dir fsyncs NUMBERS_DIR */
    truncate_log();
    p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "number", "+61400000199");
    cJSON_AddStringToObject(p, "direction", "in");
    cJSON_AddStringToObject(p, "body", "durability");
    cJSON_AddNumberToObject(p, "ts", 1000);
    r = ipc_call("storage", "history.add_sms", p, &err);
    CHECK(r != NULL && err == IPC_OK);
    cJSON_Delete(r);
    CHECK(log_contains_line(DATA_DIR "/content/numbers"));

    /* 2. Deleting the thread fsyncs the number dir and parent NUMBERS_DIR */
    truncate_log();
    p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "number", "+61400000199");
    r = ipc_call("storage", "history.messages_delete_thread", p, &err);
    CHECK(r != NULL && err == IPC_OK);
    cJSON_Delete(r);
    CHECK(log_contains_line(DATA_DIR "/content/numbers/+61400000199"));
    CHECK(log_contains_line(DATA_DIR "/content/numbers"));

    /* 3. Clearing draft ("") fsyncs parent dir (CONTENT_DIR) after unlink */
    p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "number", "+61400000199");
    cJSON_AddStringToObject(p, "body", "unsent");
    r = ipc_call("storage", "draft.set", p, &err);
    CHECK(r != NULL && err == IPC_OK);
    cJSON_Delete(r);

    truncate_log();
    p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "number", "+61400000199");
    cJSON_AddStringToObject(p, "body", "");
    r = ipc_call("storage", "draft.set", p, &err);
    CHECK(r != NULL && err == IPC_OK);
    cJSON_Delete(r);
    CHECK(log_contains_line(DATA_DIR "/content"));

    kill(pid, SIGTERM);
    int st = 0;
    CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
    unlink(SOCK_PATH);
    unlink(FSYNC_LOG);

    printf(failures ? "\n%d CHECK(S) FAILED\n" : "\nPASS: fsync durability\n", failures);
    return failures ? 1 : 0;
}
