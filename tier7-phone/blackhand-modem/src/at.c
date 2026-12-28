/*
 * at.c: see at.h.
 */
#include "at.h"
#include "parse.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <poll.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static int port = -1;      /* the tty, or the software serial's GPIO0 events */
static char rbuf[2048];
static size_t rlen;
static at_line_fn urc_fn;
static int watch_fd = -1;
static void (*watch_fn)(void);

/* ── software serial ──
 * The carrier crosses UART2's lines: the modem's TXD reaches GPIO0 and its
 * RXD GPIO1, so the UART can't talk to it. Receive: the kernel timestamps
 * every edge on GPIO0 and the bits are read back from the times. Send: GPIO1
 * is set bit by bit against a busy-waited clock. */
#define RX_GPIO 0
#define TX_GPIO 1
static int tx_fd = -1;
static long long bit_ns;              /* 0: the port is a tty */
static long long rx_start;            /* the start bit's falling edge, 0 between characters */
static int rx_level = 1, rx_bit, rx_byte;

int at_fd(void) { return port; }
void at_on_urc(at_line_fn fn) { urc_fn = fn; }
void at_watch(int fd, void (*fn)(void)) { watch_fd = fd; watch_fn = fn; }

static long long now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);   /* the clock the kernel stamps GPIO events with */
    return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

/* One line of gpiochip0: an output at `value`, or (value < 0) an input that
 * reports both edges. The request's fd, or -1. */
static int gpio_line(unsigned offset, int value) {
    struct gpio_v2_line_request rq;
    int chip = open("/dev/gpiochip0", O_RDWR | O_CLOEXEC);
    if (chip < 0) return -1;
    memset(&rq, 0, sizeof(rq));
    rq.offsets[0] = offset;
    rq.num_lines = 1;
    if (value < 0) {
        rq.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_BIAS_PULL_UP |
                          GPIO_V2_LINE_FLAG_EDGE_RISING | GPIO_V2_LINE_FLAG_EDGE_FALLING;
        rq.event_buffer_size = 1024;      /* the kernel's most: ~100 characters between reads */
    } else {
        rq.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
        rq.config.num_attrs = 1;
        rq.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
        rq.config.attrs[0].attr.values = (unsigned)value;
        rq.config.attrs[0].mask = 1;
    }
    snprintf(rq.consumer, sizeof(rq.consumer), "modem-%s", value < 0 ? "rx" : "tx");
    int r = ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &rq);
    close(chip);
    return r == 0 ? rq.fd : -1;
}

/* Sample every bit due before `t` at the line's level: no edge came between. */
static void rx_advance(long long t) {
    while (rx_start) {
        long long due = rx_start + bit_ns * 3 / 2 + bit_ns * rx_bit;
        if (due >= t) return;
        if (rx_bit < 8) {
            rx_byte |= rx_level << rx_bit++;
            continue;
        }
        if (rx_level && rlen < sizeof(rbuf) - 1) rbuf[rlen++] = (char)rx_byte;   /* else a framing error */
        rx_start = 0;
    }
}

static int soft_fill(void) {
    struct gpio_v2_line_event e[64];
    ssize_t r;
    while ((r = read(port, e, sizeof(e))) > 0)
        for (size_t i = 0; i < (size_t)r / sizeof(e[0]); i++) {
            long long t = (long long)e[i].timestamp_ns;
            rx_advance(t);
            rx_level = e[i].id == GPIO_V2_LINE_EVENT_RISING_EDGE;
            if (!rx_level && !rx_start) { rx_start = t; rx_bit = 0; rx_byte = 0; }
        }
    if (r < 0 && errno != EAGAIN && errno != EINTR) return -1;
    /* A character's last bits may bring no edge. The margin covers an edge
     * that happened but isn't read yet. */
    rx_advance(now_ns() - 2 * bit_ns);
    return 0;
}

static int soft_write(const char *s, size_t n) {
    struct sched_param hi = {.sched_priority = 50}, normal = {.sched_priority = 0};
    struct gpio_v2_line_values v = {.mask = 1};
    int ok = 0;
    sched_setscheduler(0, SCHED_FIFO, &hi);   /* nothing else runs on this core mid-character */
    for (; n && ok == 0; s++, n--) {
        unsigned frame = 0x200u | (unsigned)(unsigned char)*s << 1;   /* start 0, 8 bits LSB first, stop 1 */
        long long t = now_ns();
        for (int b = 0; b < 10 && ok == 0; b++) {
            v.bits = frame >> b & 1;
            ok = ioctl(tx_fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &v);
            for (t += bit_ns; now_ns() < t;) {}
        }
    }
    sched_setscheduler(0, SCHED_OTHER, &normal);
    return ok == 0 ? 0 : -1;
}

static int soft_open(int baud) {
    struct gpio_v2_line_values v = {.mask = 1};
    tx_fd = gpio_line(TX_GPIO, 1);   /* idle high */
    port = gpio_line(RX_GPIO, -1);
    if (tx_fd < 0 || port < 0) return -1;
    fcntl(port, F_SETFL, O_NONBLOCK);
    rx_level = ioctl(port, GPIO_V2_LINE_GET_VALUES_IOCTL, &v) == 0 ? (int)(v.bits & 1) : 1;
    rx_start = 0;
    bit_ns = 1000000000LL / baud;
    return 0;
}

int at_open(const char *path, int baud) {
    struct termios t;
    at_close();
    rlen = 0;
    if (!strcmp(path, AT_SOFT_PORT)) {
        if (soft_open(baud) != 0) { at_close(); return -1; }
        return 0;
    }
    port = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (port < 0) return -1;
    if (tcgetattr(port, &t) != 0) { at_close(); return -1; }
    cfmakeraw(&t);
    cfsetispeed(&t, baud == 9600 ? B9600 : B115200);
    cfsetospeed(&t, baud == 9600 ? B9600 : B115200);
    t.c_cflag |= CLOCAL | CREAD;
    t.c_cflag &= ~(unsigned)(CRTSCTS | CSTOPB);   /* RTS/CTS aren't wired */
    if (tcsetattr(port, TCSANOW, &t) != 0) { at_close(); return -1; }
    tcflush(port, TCIOFLUSH);
    return 0;
}

void at_close(void) {
    if (port >= 0) close(port);
    if (tx_fd >= 0) close(tx_fd);   /* GPIO1 goes back to an input */
    port = tx_fd = -1;
    bit_ns = 0;
    rlen = 0;
}

int at_poll_ms(int ms) { return bit_ns && rx_start && ms > 3 ? 3 : ms; }

static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static int write_all(const char *s, size_t n) {
    if (bit_ns) return soft_write(s, n);
    long until = now_ms() + 2000;
    while (n) {
        ssize_t w = write(port, s, n);
        if (w > 0) { s += w; n -= (size_t)w; continue; }
        if (w < 0 && errno != EAGAIN && errno != EINTR) return -1;
        if (now_ms() > until) return -1;
        struct pollfd p = {port, POLLOUT, 0};
        poll(&p, 1, 100);
    }
    return 0;
}

/* Read what is there. -1 if the port failed. */
static int fill(void) {
    if (rlen == sizeof(rbuf) - 1) rlen = 0;   /* a line this long is noise */
    if (bit_ns) return soft_fill();
    ssize_t r = read(port, rbuf + rlen, sizeof(rbuf) - 1 - rlen);
    if (r > 0) { rlen += (size_t)r; return 0; }
    if (r == 0 || (errno != EAGAIN && errno != EINTR)) return -1;
    return 0;
}

/* The next complete line, without "\r\n", into out; 0 if none yet. */
static int next_line(char *out, size_t size) {
    for (;;) {
        char *nl = memchr(rbuf, '\n', rlen);
        if (!nl) return 0;
        size_t n = (size_t)(nl - rbuf);
        size_t keep = n;
        while (keep && (rbuf[keep - 1] == '\r' || rbuf[keep - 1] == ' ')) keep--;
        size_t start = 0;
        while (start < keep && rbuf[start] == '\r') start++;
        size_t len = keep - start < size ? keep - start : size - 1;
        memcpy(out, rbuf + start, len);
        out[len] = '\0';
        memmove(rbuf, nl + 1, rlen - n - 1);
        rlen -= n + 1;
        if (len) return 1;
    }
}

static int all_hex(const char *s) {
    size_t n = strlen(s);
    return n >= 2 && strspn(s, "0123456789ABCDEFabcdef") == n;
}

void at_pump(void) {
    char line[1024];
    if (port < 0) return;
    if (fill() < 0) { at_close(); return; }
    while (next_line(line, sizeof(line)))
        if (urc_fn) urc_fn(line, NULL);
}

/* Wait for the final result, routing lines. `prompt`: return 2 when the
 * "> " of AT+CMGS arrives. `dial`: NO CARRIER etc. end the command. */
static int wait_final(long until, const char *prefix, at_line_fn on_line, void *ctx,
                      char *err, size_t err_size, int prompt, int dial) {
    char line[1024];
    if (err_size) err[0] = '\0';
    for (;;) {
        while (next_line(line, sizeof(line))) {
            int f = at_final(line);
            if (!f && dial && (!strcmp(line, "NO CARRIER") || !strcmp(line, "BUSY") ||
                               !strcmp(line, "NO ANSWER") || !strcmp(line, "NO DIALTONE")))
                f = -1;
            if (f) {
                if (f < 0 && err_size) snprintf(err, err_size, "%s", line);
                return f;
            }
            int mine = prefix && (!strncmp(line, prefix, strlen(prefix)) || all_hex(line));
            if (mine && on_line) on_line(line, ctx);
            if ((!mine || !prefix[0]) && urc_fn) urc_fn(line, NULL);
        }
        if (prompt && rlen >= 1 && memchr(rbuf, '>', rlen)) { rlen = 0; return 2; }
        long left = until - now_ms();
        if (left <= 0) return 0;
        struct pollfd p[2] = {{port, POLLIN, 0}, {watch_fd, POLLIN, 0}};
        int n = poll(p, watch_fd >= 0 && watch_fn ? 2 : 1, at_poll_ms((int)(left < 200 ? left : 200)));
        if (n < 0 && errno != EINTR) return 0;
        if (((n > 0 && (p[0].revents & POLLIN)) || bit_ns) && fill() < 0) { at_close(); return 0; }
        if (n > 0 && (p[0].revents & (POLLERR | POLLHUP))) { at_close(); return 0; }
        if (n > 0 && watch_fd >= 0 && (p[1].revents & POLLIN)) watch_fn();
    }
}

int at_cmd(const char *cmd, int timeout_ms, const char *prefix,
           at_line_fn on_line, void *ctx, char *err, size_t err_size) {
    if (port < 0) { if (err_size) snprintf(err, err_size, "no modem"); return 0; }
    at_pump();   /* unsolicited lines that came first are handled first */
    if (port < 0 || write_all(cmd, strlen(cmd)) < 0 || write_all("\r", 1) < 0) {
        at_close();
        return 0;
    }
    int dial = !strncmp(cmd, "ATD", 3) || !strcmp(cmd, "ATA");
    return wait_final(now_ms() + timeout_ms, prefix, on_line, ctx, err, err_size, 0, dial);
}

int at_send_pdu(int tpdu_len, const char *hex, char *err, size_t err_size) {
    char cmd[32];
    if (port < 0) { if (err_size) snprintf(err, err_size, "no modem"); return 0; }
    at_pump();
    snprintf(cmd, sizeof(cmd), "AT+CMGS=%d\r", tpdu_len);
    if (port < 0 || write_all(cmd, strlen(cmd)) < 0) { at_close(); return 0; }
    int r = wait_final(now_ms() + 5000, NULL, NULL, NULL, err, err_size, 1, 0);
    if (r != 2) {
        if (r == 0) write_all("\x1b", 1);   /* no prompt: cancel the command */
        return r == 1 ? -1 : r;
    }
    if (write_all(hex, strlen(hex)) < 0 || write_all("\x1a", 1) < 0) { at_close(); return 0; }
    /* The network can take a while to accept it; 27.005 allows minutes. */
    return wait_final(now_ms() + 90000, "+CMGS:", NULL, NULL, err, err_size, 0, 0);
}
