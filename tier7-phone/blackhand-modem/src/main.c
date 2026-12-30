#define _GNU_SOURCE   /* struct ucred */
/*
 * blackhand-modem: calls, SMS and GPS over the SIM7600, on /run/bh-modem.sock.
 *
 *   status                        modem, SIM, network, the call, the SMS queue
 *   sim.unlock {pin}
 *   call.dial {number} | call.answer | call.hangup
 *   call.dtmf {digits} | call.mute {on} | call.speaker {on} | call.volume {level 0-5}
 *   sms.send {number, body}       queued; status says when it failed
 *   gps {on}                      status has the position
 *   at {cmd}                      a raw AT command, for root only (bring-up by hand)
 *
 * One thread: the loop watches the socket and the modem's port. While a
 * modem command runs, status is still answered and one other request waits
 * for the command to end (at most ~3 s, then "busy"); any more are "busy".
 */
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "at.h"
#include "cJSON.h"
#include "ipc.h"
#include "modem.h"

static volatile sig_atomic_t stopping;
static void request_stop(int sig) { (void)sig; stopping = 1; }

static int listen_fd = -1;

static const char *param_str(cJSON *req, const char *key) {
    cJSON *v = cJSON_GetObjectItem(cJSON_GetObjectItem(req, "params"), key);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

static int param_int(cJSON *req, const char *key, int *out) {
    cJSON *v = cJSON_GetObjectItem(cJSON_GetObjectItem(req, "params"), key);
    if (cJSON_IsBool(v)) { *out = cJSON_IsTrue(v); return 0; }
    if (!cJSON_IsNumber(v)) return -1;
    *out = v->valueint;
    return 0;
}

static int peer_is_root(int fd) {
    struct ucred cred;
    socklen_t len = sizeof(cred);
    return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) == 0 && cred.uid == 0;
}

static void reply(int fd, int id, const char *why) {
    if (why) ipc_reply_error(fd, id, why);
    else ipc_reply(fd, id, cJSON_CreateString("ok"));
}

static void dispatch(int fd, cJSON *req, int busy) {
    cJSON *m = cJSON_GetObjectItem(req, "method"), *idv = cJSON_GetObjectItem(req, "id");
    const char *method = cJSON_IsString(m) ? m->valuestring : "";
    int id = cJSON_IsNumber(idv) ? idv->valueint : 0, v;

    if (!strcmp(method, "status")) { ipc_reply(fd, id, modem_status()); return; }
    if (busy) { ipc_reply_error(fd, id, "busy"); return; }

    if (!strcmp(method, "sim.unlock")) reply(fd, id, modem_sim_unlock(param_str(req, "pin")));
    else if (!strcmp(method, "call.dial")) reply(fd, id, modem_dial(param_str(req, "number")));
    else if (!strcmp(method, "call.answer")) reply(fd, id, modem_answer());
    else if (!strcmp(method, "call.hangup")) reply(fd, id, modem_hangup());
    else if (!strcmp(method, "call.dtmf")) reply(fd, id, modem_dtmf(param_str(req, "digits")));
    else if (!strcmp(method, "call.mute"))
        reply(fd, id, param_int(req, "on", &v) ? "missing on" : modem_mute(v != 0));
    else if (!strcmp(method, "call.speaker"))
        reply(fd, id, param_int(req, "on", &v) ? "missing on" : modem_speaker(v != 0));
    else if (!strcmp(method, "call.volume"))
        reply(fd, id, param_int(req, "level", &v) ? "missing level" : modem_volume(v));
    else if (!strcmp(method, "sms.send"))
        reply(fd, id, modem_sms_send(param_str(req, "number"), param_str(req, "body")));
    else if (!strcmp(method, "gps"))
        reply(fd, id, param_int(req, "on", &v) ? "missing on" : modem_gps(v != 0));
    else if (!strcmp(method, "at")) {
        const char *why = "root only";
        cJSON *lines = peer_is_root(fd) ? modem_raw(param_str(req, "cmd"), &why) : NULL;
        if (lines) ipc_reply(fd, id, lines);
        else ipc_reply_error(fd, id, why);
    } else ipc_reply_error(fd, id, "unknown method");
}

/* The request waiting for the modem command that runs now; fd -1 if none. */
static struct { int fd; cJSON *req; time_t since; } parked = {-1, NULL, 0};

static void run_parked(int busy) {
    if (parked.fd < 0) return;
    int fd = parked.fd;
    cJSON *req = parked.req;
    parked.fd = -1;
    parked.req = NULL;
    dispatch(fd, req, busy);
    cJSON_Delete(req);
    close(fd);
}

/* One client, one request (that is how ipc_call talks). */
static void serve(int busy) {
    static char buf[IPC_MAX_MSG];
    int fd = ipc_server_accept(listen_fd);
    if (fd < 0) return;
    if (recv_msg(fd, buf, sizeof(buf)) > 0) {
        cJSON *req = cJSON_Parse(buf);
        const char *method = cJSON_GetStringValue(cJSON_GetObjectItem(req, "method"));
        if (req && busy && parked.fd < 0 && !(method && !strcmp(method, "status"))) {
            parked.fd = fd;
            parked.req = req;
            parked.since = time(NULL);
            return;
        }
        if (req) dispatch(fd, req, busy);
        else ipc_reply_error(fd, 0, "bad JSON");
        cJSON_Delete(req);
    }
    close(fd);
}

static void serve_busy(void) {
    serve(1);
    if (parked.fd >= 0 && time(NULL) - parked.since > 2) run_parked(1);   /* waited too long: "busy" */
}

int main(void) {
    struct sigaction sa = {0};
    sa.sa_handler = request_stop;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    listen_fd = ipc_server_listen(IPC_RUN_DIR "/bh-modem.sock");
    if (listen_fd < 0) {
        fprintf(stderr, "blackhand-modem: can't listen on %s/bh-modem.sock\n", IPC_RUN_DIR);
        return 1;
    }
    at_on_urc(modem_urc);
    at_watch(listen_fd, serve_busy);
    fprintf(stderr, "blackhand-modem: listening\n");

    while (!stopping) {
        modem_tick();
        run_parked(0);
        struct pollfd p[2] = {{listen_fd, POLLIN, 0}, {at_fd(), POLLIN, 0}};
        int n = poll(p, at_fd() >= 0 ? 2 : 1, at_poll_ms(500));
        if (n < 0 && errno != EINTR) break;
        if (n > 0 && (p[0].revents & POLLIN)) { serve(0); run_parked(0); }
        /* On a timeout too: the software serial may hold a character's end. */
        if (at_fd() >= 0 && (n == 0 || (p[1].revents & (POLLIN | POLLERR | POLLHUP)))) at_pump();
    }
    at_close();
    close(listen_fd);
    unlink(IPC_RUN_DIR "/bh-modem.sock");
    return 0;
}
