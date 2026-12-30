/*
 * at.h: the modem's serial port, one command at a time.
 *
 * Every line the modem sends is either the answer to the command being run
 * or unsolicited (RING, +CMTI, ...): those go to the handler set with
 * at_on_urc, whether they arrive during a command or between commands.
 */
#pragma once

#include <stddef.h>

typedef void (*at_line_fn)(const char *line, void *ctx);

/* The software serial on GPIO0 (in) and GPIO1 (out), as a path. */
#define AT_SOFT_PORT "gpio"
/* Open and set up the port (8N1 at 9600 or 115200, raw, no flow control).
 * 0 or -1. */
int  at_open(const char *path, int baud);
void at_close(void);
/* The fd to poll for input, or -1. */
int  at_fd(void);
/* A poll timeout no longer than `ms`: the software serial needs at_pump
 * soon after a character starts, as its last bits may bring no edge. */
int  at_poll_ms(int ms);

/* Where unsolicited lines go. */
void at_on_urc(at_line_fn fn);
/* While a command waits, `fd` is watched too and `fn` called when it is
 * readable (the IPC socket: status is answered during a slow command). */
void at_watch(int fd, void (*fn)(void));

/* Run `cmd` (no "\r"), waiting up to timeout_ms for its final result.
 * Lines that start with `prefix`, or are all hex digits (PDUs), go to
 * on_line; an empty prefix sends it every line. Returns 1 OK, -1 an error
 * (its line in err), 0 no answer in time or the port failed. */
int at_cmd(const char *cmd, int timeout_ms, const char *prefix,
           at_line_fn on_line, void *ctx, char *err, size_t err_size);

/* AT+CMGS in PDU mode: the command, the "> " prompt, the PDU and Ctrl-Z.
 * Returns as at_cmd. */
int at_send_pdu(int tpdu_len, const char *hex, char *err, size_t err_size);

/* Read what has arrived and hand complete lines to the URC handler. */
void at_pump(void);
