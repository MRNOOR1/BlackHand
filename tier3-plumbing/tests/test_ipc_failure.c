#include "ipc.h"
#include <assert.h>
#include <arpa/inet.h>
#include <signal.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static long ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}
/* The UI's short waits: a stuck service costs ipc_wait_ms once, then 200 ms,
 * and is waited for again as soon as it answers. */
static void test_wait(void) {
    char path[64], buf[256];
    int error = 0;
    snprintf(path, sizeof(path), "/tmp/bh-wait-%d.sock", (int)getpid());
    int server = ipc_server_listen(path);
    assert(server >= 0);
    ipc_wait_ms = 600;
    long t = ms();
    assert(!ipc_call(path, "x", NULL, &error) && error == IPC_ERR_TIMEOUT);
    assert(ms() - t >= 590 && ms() - t < 1500);
    t = ms();
    assert(!ipc_call(path, "x", NULL, &error) && error == IPC_ERR_TIMEOUT);
    assert(ms() - t >= 190 && ms() - t < 550);
    pid_t child = fork();
    if (child == 0) {
        for (int i = 0; i < 4; i++) {
            int fd = ipc_server_accept(server);   /* the first two gave up */
            if (i == 3) usleep(400000);           /* slow, but within the wait */
            if (recv_msg(fd, buf, sizeof(buf)) > 0) ipc_reply(fd, 1, cJSON_CreateString("ok"));
            close(fd);
        }
        _exit(0);
    }
    cJSON *r = ipc_call(path, "x", NULL, &error);
    assert(r && error == IPC_OK);
    cJSON_Delete(r);
    r = ipc_call(path, "x", NULL, &error);
    assert(r && error == IPC_OK);
    cJSON_Delete(r);
    waitpid(child, NULL, 0);
    ipc_wait_ms = 0;
    close(server);
    unlink(path);
    puts("PASS: the UI's waits: short on a stuck service, normal once it answers");
}
int main(void) {
    signal(SIGPIPE, SIG_IGN);
    int fds[2]; assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    struct timeval tv = {0, 10000};
    assert(setsockopt(fds[0], SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == 0);
    uint32_t n = htonl(4);
    assert(write(fds[1], &n, 2) == 2); /* incomplete header */
    char buf[16];
    assert(recv_msg(fds[0], buf, sizeof(buf)) < 0);
    assert(send_msg(fds[0], "new request") < 0); /* never reuse a broken frame */
    close(fds[0]); close(fds[1]);
    puts("PASS: incomplete frame invalidates connection");
    test_wait();
}
