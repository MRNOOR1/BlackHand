/*
 * ipc.h: how Black Hand daemons and the UI talk.
 *
 * Each daemon listens on a Unix socket, /run/bh-<name>.sock. A message is a
 * 4-byte big-endian length followed by that many bytes of JSON:
 *   request   {"jsonrpc":"2.0","id":1,"method":"contacts.list","params":{...}}
 *   reply     {"jsonrpc":"2.0","id":1,"result":...}
 *   or        {"jsonrpc":"2.0","id":1,"error":"why"}
 * A connection carries any number of request/reply pairs, one at a time.
 */
#pragma once

#include <stddef.h>
#include "cJSON.h"

#define IPC_OK               0
#define IPC_ERR_INVALID_ARG -1
#define IPC_ERR_SOCKET      -2
#define IPC_ERR_CONNECT     -3   /* service not running (yet) */
#define IPC_ERR_SEND        -4
#define IPC_ERR_RECV        -5
#define IPC_ERR_TOO_LARGE   -6   /* reply bigger than the caller's buffer */
#define IPC_ERR_BIND        -7
#define IPC_ERR_LISTEN      -8
#define IPC_ERR_TIMEOUT     -9   /* service alive but did not answer in time */
#define IPC_ERR_REMOTE     -10   /* service answered with an error */

/* Daemons listen on IPC_RUN_DIR/bh-<name>.sock. Overridable at build time
 * so the host tests can run real daemons and the UI in a temp dir. */
#ifndef IPC_RUN_DIR
#define IPC_RUN_DIR "/run"
#endif

/* Largest message, including the terminating NUL. Daemons bound every
 * reply below it (see blackhand-storage's history caps). */
#define IPC_MAX_MSG 32768

/* Every client socket gives up on connect, send or receive after this.
 * Daemons answer from memory or do bounded work, so a timeout means the
 * service is stuck. blackhand-init's shutdown grace must stay above it. */
#ifndef IPC_TIMEOUT_SEC
#define IPC_TIMEOUT_SEC 20
#endif

/* For the UI, which freezes while it waits: when set, ipc_call gives up after
 * this many ms, and after 200 ms on a service that was late last time, until
 * it answers again. 0: IPC_TIMEOUT_SEC. */
extern int ipc_wait_ms;

/* Server: socket, unlink a stale one, bind, listen. Returns the fd or IPC_ERR_*. */
int ipc_server_listen(const char *path);
/* accept() with a 2 s I/O timeout, so one stuck client can't hold a daemon. */
int ipc_server_accept(int server_fd);
/* Reply to request `id`. ipc_reply takes ownership of `result`. */
void ipc_reply(int fd, int id, cJSON *result);
void ipc_reply_error(int fd, int id, const char *message);

/* Client. Returns the connected fd or IPC_ERR_*. */
int ipc_client_connect(const char *path);
/* One round trip: connect, send `json`, read the reply into buf, close. */
int ipc_request(const char *path, const char *json, char *buf, size_t buf_size);
/* One round trip to `service` ("storage" means /run/bh-storage.sock) calling
 * `method` with `params` (owned, may be NULL). Returns the reply's result,
 * which the caller frees, or NULL with *error (if given) set to IPC_ERR_*. */
cJSON *ipc_call(const char *service, const char *method, cJSON *params, int *error);

/* Framing. recv_msg returns the length, or -1 (errno EMSGSIZE when the
 * message did not fit). Any framing failure shuts the stream down: the
 * caller must close it, since the next byte is no longer a length. */
int  send_msg(int fd, const char *msg);
int  recv_msg(int fd, char *buffer, int buffer_size);
void ipc_close(int fd);
