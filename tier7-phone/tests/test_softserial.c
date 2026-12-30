/* The software serial's receive side: edges as the kernel reports them, with
 * jitter, read back into characters. at.c is included for its statics; a
 * pipe stands in for the GPIO event fd. */
#include "../blackhand-modem/src/at.c"
#include <assert.h>
#include <stdlib.h>

static int wfd;
static long long t;     /* the line's time, ns */
static int level = 1;

static void edge(int to) {
    if (to == level) return;
    struct gpio_v2_line_event e;
    memset(&e, 0, sizeof(e));
    e.timestamp_ns = (unsigned long long)(t + rand() % 30001 - 15000);   /* +-15 us */
    e.id = to ? GPIO_V2_LINE_EVENT_RISING_EDGE : GPIO_V2_LINE_EVENT_FALLING_EDGE;
    assert(write(wfd, &e, sizeof(e)) == sizeof(e));
    level = to;
}

/* One character, 8N1; stop = 0 sends a framing error. */
static void send_char(unsigned char c, int stop) {
    edge(0);
    t += bit_ns;
    for (int b = 0; b < 8; b++) { edge(c >> b & 1); t += bit_ns; }
    edge(stop);
    t += bit_ns;
    edge(1);
}

/* What the receiver makes of everything sent so far. */
static size_t received(void) {
    fill();
    return rlen;
}

int main(void) {
    int fds[2];
    char all[256];

    assert(pipe(fds) == 0);
    port = fds[0];
    wfd = fds[1];
    fcntl(port, F_SETFL, O_NONBLOCK);
    bit_ns = 1000000000LL / 9600;
    t = now_ns() - 1000000000LL;   /* the past: every character is complete */

    const char *msg = "AT\r\r\nOK\r\n+CMTI: \"ME\",3\r\n";
    for (const char *p = msg; *p; p++) send_char((unsigned char)*p, 1);
    assert(received() == strlen(msg) && !memcmp(rbuf, msg, rlen));

    /* Every byte value, back to back with no idle time between. */
    rlen = 0;
    for (int i = 0; i < 256; i++) {
        all[i] = (char)i;
        send_char((unsigned char)i, 1);
        fill();   /* keeps the pipe from filling up */
    }
    assert(received() == 256 && !memcmp(rbuf, all, 256));

    /* A broken stop bit drops that character only. */
    rlen = 0;
    send_char('A', 1);
    send_char('x', 0);
    t += 3 * bit_ns;
    send_char('B', 1);
    assert(received() == 2 && !memcmp(rbuf, "AB", 2));

    /* A character still arriving is not given out before its stop bit. */
    rlen = 0;
    t = now_ns();
    edge(0);
    assert(received() == 0 && at_poll_ms(500) == 3);

    printf("PASS: software serial reads 9600 8N1 from edge times\n");
    return 0;
}
