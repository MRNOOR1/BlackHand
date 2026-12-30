/* ipc.c: see ipc.h. */

#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <limits.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <arpa/inet.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>
#include "ipc.h"

static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int socket_timeout_ms(int fd, int optname)
{
    struct timeval tv = { 0, 0 };
    socklen_t len = sizeof(tv);
    if (getsockopt(fd, SOL_SOCKET, optname, &tv, &len) == 0 &&
        (tv.tv_sec > 0 || tv.tv_usec > 0)) {
        long ms = (long)tv.tv_sec * 1000L + (tv.tv_usec + 999L) / 1000L;
        if (ms <= 0) return 1;
        return ms > INT_MAX ? INT_MAX : (int)ms;
    }
    return IPC_TIMEOUT_SEC * 1000;
}

static int wait_io(int fd, short events, int64_t deadline_ms)
{
    for (;;) {
        int64_t rem = deadline_ms - now_ms();
        if (rem <= 0) {
            errno = EAGAIN;
            return -1;
        }
        int timeout = rem > INT_MAX ? INT_MAX : (int)rem;
        struct pollfd pfd = { .fd = fd, .events = events, .revents = 0 };
        int rc = poll(&pfd, 1, timeout);
        if (rc < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (rc == 0) {
            errno = EAGAIN;
            return -1;
        }
        return 0;
    }
}

/* send()/recv() may move fewer bytes than asked; loop until all are done
 * within a single CLOCK_MONOTONIC deadline. */

static int send_all(int fd, const void *buf, size_t len, int64_t deadline_ms)
{
    const char *p = (const char *)buf;
    size_t sent = 0;
    while (sent < len) {
        if (wait_io(fd, POLLOUT, deadline_ms) < 0)
            return -1;
#ifdef MSG_NOSIGNAL
        ssize_t n = send(fd, p + sent, len - sent, MSG_NOSIGNAL);
#else
        int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
        ssize_t n = send(fd, p + sent, len - sent, 0);
#endif
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            return -1;
        }
        if (n == 0) { errno = ECONNRESET; return -1; }
        sent += (size_t)n;
    }
    return 0;
}

static int recv_all(int fd, void *buf, size_t len, int64_t deadline_ms)
{
    char *p = (char *)buf;
    size_t received = 0;
    while (received < len) {
        if (wait_io(fd, POLLIN, deadline_ms) < 0)
            return -1;
        ssize_t n = recv(fd, p + received, len - received, 0);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            return -1;
        }
        if (n == 0) { errno = ECONNRESET; return -1; }  /* peer hung up */
        received += (size_t)n;
    }
    return 0;
}

/* Set before connect(): on Linux an AF_UNIX connect() to a server that is
 * not accepting waits using SO_SNDTIMEO, so this bounds connect() as well
 * as send and receive. */
static void set_timeouts(int fd, int ms)
{
    struct timeval tv = { .tv_sec = ms / 1000, .tv_usec = ms % 1000 * 1000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

/* ── Server ──────────────────────────────────────────────────────────────*/

int ipc_server_listen(const char *path)
{
    if (!path || strlen(path) >= sizeof(((struct sockaddr_un *)0)->sun_path))
        return IPC_ERR_INVALID_ARG;

#ifdef SOCK_CLOEXEC
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
#else
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd >= 0) fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
    if (fd < 0) return IPC_ERR_SOCKET;

    unlink(path);

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return IPC_ERR_BIND;
    }

    struct group *gr = getgrnam("bh-ipc");
    if (gr) {
        if ((chown(path, (uid_t)-1, gr->gr_gid) != 0 || chmod(path, 0660) != 0) &&
            errno != EINVAL && errno != EOPNOTSUPP) {
            int saved = errno;
            close(fd);
            unlink(path);
            errno = saved;
            return IPC_ERR_BIND;
        }
    } else {
        if (chmod(path, 0600) != 0 &&
            errno != EINVAL && errno != EOPNOTSUPP) {
            int saved = errno;
            close(fd);
            unlink(path);
            errno = saved;
            return IPC_ERR_BIND;
        }
    }

    if (listen(fd, 5) < 0) {
        close(fd);
        return IPC_ERR_LISTEN;
    }

    return fd;
}

/* Bound accepted peers too; a partial frame must not monopolise a daemon. */
int ipc_server_accept(int server_fd)
{
#ifdef SOCK_CLOEXEC
    int fd = accept4(server_fd, NULL, NULL, SOCK_CLOEXEC);
#else
    int fd = accept(server_fd, NULL, NULL);
    if (fd >= 0) fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
    if (fd >= 0) {
        struct timeval tv = { .tv_sec = 2, .tv_usec = 0 };
        if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) != 0 ||
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) != 0) {
            int saved = errno; close(fd); errno = saved; return -1;
        }
    }
    return fd;
}

/* Poison the stream on framing failure. The caller still owns close(). */
static int frame_failed(int fd)
{
    int saved = errno;
    shutdown(fd, SHUT_RDWR);
    errno = saved;
    return -1;
}

/* ── Client ──────────────────────────────────────────────────────────────*/

int ipc_wait_ms;

static int client_connect(const char *path, int ms)
{
    if (!path || strlen(path) >= sizeof(((struct sockaddr_un *)0)->sun_path))
        return IPC_ERR_INVALID_ARG;

#ifdef SOCK_CLOEXEC
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
#else
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd >= 0) fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
    if (fd < 0) return IPC_ERR_SOCKET;

    set_timeouts(fd, ms);

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);

    while (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        if (errno == EINTR)
            continue;
        if (errno == EISCONN)
            break;
        int saved = errno;
        close(fd);
        errno = saved;
        return IPC_ERR_CONNECT;
    }

    return fd;
}

int ipc_client_connect(const char *path)
{
    return client_connect(path, IPC_TIMEOUT_SEC * 1000);
}

static int request(const char *path, const char *json, char *buf, size_t buf_size, int ms)
{
    if (!path || !json || !buf || buf_size == 0) return IPC_ERR_INVALID_ARG;

    int fd = client_connect(path, ms);
    if (fd < 0) return fd;

    if (send_msg(fd, json) != 0) {
        int e = errno;
        ipc_close(fd);
        if (e == EMSGSIZE) return IPC_ERR_TOO_LARGE;
        return (e == EAGAIN || e == EWOULDBLOCK || e == ETIMEDOUT) ? IPC_ERR_TIMEOUT : IPC_ERR_SEND;
    }

    int n = recv_msg(fd, buf, (int)buf_size);
    int e = errno;              /* capture before close() can clobber it */
    ipc_close(fd);

    if (n >= 0)                                            return IPC_OK;
    if (e == EMSGSIZE)                                     return IPC_ERR_TOO_LARGE;
    if (e == EAGAIN || e == EWOULDBLOCK || e == ETIMEDOUT) return IPC_ERR_TIMEOUT;
    return IPC_ERR_RECV;
}

int ipc_request(const char *path, const char *json, char *buf, size_t buf_size)
{
    return request(path, json, buf, buf_size, IPC_TIMEOUT_SEC * 1000);
}

/* "storage" -> /run/bh-storage.sock; a path is used as it is. */
static int socket_path(const char *service, char *out, size_t size)
{
    int n;
    if (!service || !service[0]) return -1;
    if (service[0] == '/') n = snprintf(out, size, "%s", service);
    else n = snprintf(out, size, IPC_RUN_DIR "/bh-%s.sock", service);
    return (n < 0 || (size_t)n >= size) ? -1 : 0;
}

cJSON *ipc_call(const char *service, const char *method, cJSON *params, int *error)
{
    char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
    int rc = IPC_ERR_INVALID_ARG;
    cJSON *resp = NULL, *result = NULL;

    if (!service || !method || socket_path(service, path, sizeof(path)) != 0) {
        cJSON_Delete(params);
        if (error) *error = IPC_ERR_INVALID_ARG;
        return NULL;
    }

    /* On the heap, not static: daemons call this from several threads. */
    char *reply = malloc(IPC_MAX_MSG);
    cJSON *req = cJSON_CreateObject();
    if (!req) {
        cJSON_Delete(params);
        free(reply);
        if (error) *error = IPC_ERR_INVALID_ARG;
        return NULL;
    }
    cJSON_AddStringToObject(req, "jsonrpc", "2.0");
    cJSON_AddNumberToObject(req, "id", 1);
    cJSON_AddStringToObject(req, "method", method);
    if (params && !cJSON_AddItemToObject(req, "params", params))
        cJSON_Delete(params);
    char *json = cJSON_PrintUnformatted(req);
    cJSON_Delete(req);
    if (json && reply) {
        /* shortcut: services are told apart by their first letter; compare
         * names when two share one. Used by the UI's one thread only. */
        static char late[256];
        char *was_late = &late[(unsigned char)service[0]];
        rc = request(path, json, reply, IPC_MAX_MSG,
                     !ipc_wait_ms ? IPC_TIMEOUT_SEC * 1000 : *was_late ? 200 : ipc_wait_ms);
        if (ipc_wait_ms)   /* a full connect queue times out as EAGAIN */
            *was_late = rc == IPC_ERR_TIMEOUT || (rc == IPC_ERR_CONNECT && errno == EAGAIN);
    }
    free(json);
    if (rc == IPC_OK) {
        resp = cJSON_Parse(reply);
        result = resp ? cJSON_DetachItemFromObject(resp, "result") : NULL;
        if (result)
            rc = IPC_OK;
        else if (resp && cJSON_GetObjectItem(resp, "error"))
            rc = IPC_ERR_REMOTE;
        else
            rc = IPC_ERR_RECV;
        cJSON_Delete(resp);
    }
    free(reply);
    if (error) *error = rc;
    return result;
}

/* ── Replies (server side) ───────────────────────────────────────────────*/

static void reply(int fd, int id, const char *key, cJSON *value)
{
    cJSON *res = cJSON_CreateObject();
    char errbuf[128];
    char *json = NULL;

    if (res) {
        cJSON_AddStringToObject(res, "jsonrpc", "2.0");
        cJSON_AddNumberToObject(res, "id", id);
        cJSON *v = value ? value : cJSON_CreateNull();
        if (!v || !cJSON_AddItemToObject(res, key, v))
            cJSON_Delete(v);
        else
            json = cJSON_PrintUnformatted(res);
        cJSON_Delete(res);
    } else {
        cJSON_Delete(value);
    }

    if (!json) {
        snprintf(errbuf, sizeof(errbuf),
                 "{\"jsonrpc\":\"2.0\",\"id\":%d,\"error\":\"reply formatting failed\"}", id);
        send_msg(fd, errbuf);
        return;
    }
    if (strlen(json) >= IPC_MAX_MSG) {
        fprintf(stderr, "ipc: reply of %zu bytes is over the limit\n", strlen(json));
        free(json);
        snprintf(errbuf, sizeof(errbuf),
                 "{\"jsonrpc\":\"2.0\",\"id\":%d,\"error\":\"reply too large\"}", id);
        send_msg(fd, errbuf);
        return;
    }
    send_msg(fd, json);
    free(json);
}

void ipc_reply(int fd, int id, cJSON *result) { reply(fd, id, "result", result); }

void ipc_reply_error(int fd, int id, const char *message)
{
    reply(fd, id, "error", cJSON_CreateString(message));
}

/* ── Transport ───────────────────────────────────────────────────────────*/

int send_msg(int fd, const char *msg)
{
    if (!msg) { errno = EINVAL; return -1; }
    size_t len = strlen(msg);
    if (len >= IPC_MAX_MSG) { errno = EMSGSIZE; return -1; }
    uint32_t net_len = htonl((uint32_t)len);
    int64_t deadline_ms = now_ms() + socket_timeout_ms(fd, SO_SNDTIMEO);
    if (send_all(fd, &net_len, sizeof(net_len), deadline_ms) < 0) return frame_failed(fd);
    if (send_all(fd, msg, len, deadline_ms) < 0) return frame_failed(fd);
    return 0;
}

int recv_msg(int fd, char *buffer, int buffer_size)
{
    if (!buffer || buffer_size <= 0) { errno = EINVAL; return -1; }

    int64_t deadline_ms = now_ms() + socket_timeout_ms(fd, SO_RCVTIMEO);
    uint32_t net_len;
    if (recv_all(fd, &net_len, sizeof(net_len), deadline_ms) < 0) return frame_failed(fd);

    uint32_t len = ntohl(net_len);

    /* Said out loud: otherwise this looks like a dropped connection. */
    if (len >= (uint32_t)buffer_size) {
        fprintf(stderr,
                "ipc: message too large - %u bytes, buffer holds %d "
                "(limit %d); response dropped\n",
                len, buffer_size, buffer_size - 1);
        errno = EMSGSIZE;
        return frame_failed(fd);
    }

    if (recv_all(fd, buffer, len, deadline_ms) < 0) return frame_failed(fd);
    buffer[len] = '\0';
    return (int)len;
}

void ipc_close(int fd)
{
    if (fd >= 0) close(fd);
}
