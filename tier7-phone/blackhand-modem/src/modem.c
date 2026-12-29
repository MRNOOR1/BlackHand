/*
 * modem.c: the SIM7600 over its UART (see modem.h).
 *
 * Bring-up: find the port that answers AT, pressing the power key once if
 * none does. Calls: AT+CLCC is polled while a call exists, and whenever an
 * unsolicited line hints at one, so a missed line can't leave a call stuck.
 * SMS in: messages stay in the modem's memory until storage has them, so a
 * crash or a full disk loses nothing. SMS out: a queue, sent part by part.
 */
#include "modem.h"
#include "at.h"
#include "modem_storage.h"
#include "parse.h"
#include "pdu.h"

#include <fcntl.h>
#include <linux/gpio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define PWRKEY_GPIO   18          /* through an N-FET: high presses the key */
#define SMS_BODY_MAX  4096        /* what storage keeps */
#define OUTBOX_MAX    8
#define INBOX_MAX     40          /* parts read per pass; the rest next pass */

/* A UART overlay's port (ttyAMA0 is Bluetooth's and never probed), then the
 * software serial the carrier needs (see at.c). BH_MODEM_PORT names another
 * (a USB adapter's /dev/ttyUSB2). */
static const char *const PORTS[] = {"/dev/ttyAMA1", "/dev/ttyAMA2", "/dev/ttyAMA3", "/dev/ttyAMA4", AT_SOFT_PORT};

static struct {
    int present;
    char port[64], error[64];
    char sim[8];              /* ready, pin, puk, locked, absent, "" before the first look */
    int reg, bars;            /* reg: 1 home, 2 roaming */
    char op[48];
    int timeouts;             /* in a row; three and the modem is gone */
    long next_bringup, last_pwrkey, next_net, next_inbox, next_ring, next_calls, next_gps;
    int sync_inbox, poll_calls, reconfigure;
    int tone;                 /* the local tone command: 1 AT+CLDTMF, 2 AT+CTTS, 0 none */
    int beep;                 /* a new SMS was stored */
    int level;                /* the AT+CLVL set, -1 unknown: ringing and calls share it */
    int speech;               /* the speech volume set, 0 unknown */
} m;
static int call_level = 3;    /* AT+CLVL in a call; ringing has its own (Settings > Sound) */

static struct {
    int active;               /* a call exists */
    int state, incoming, was_active, hung_up_by_us, muted, speaker;
    char number[32], last_result[16];
    long started, active_since;
} call;

static struct {
    int on, have;             /* have: a position since it was turned on */
    long since, seen;         /* when it was turned on, and the last position */
    gps_fix fix;
} gps;

static struct {
    char number[24], body[SMS_BODY_MAX + 1];
    int next_part, tries;
} outbox[OUTBOX_MAX];
static int outbox_n;
static char sms_error[96];
static int sms_unsaved;
static uint8_t sms_ref;

static long mono(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec;
}

/* ── AT, with the modem's health kept ── */

static int cmd(const char *c, int timeout_ms, const char *prefix, at_line_fn fn, void *ctx,
               char *err, size_t err_size) {
    char e[96];
    int r = at_cmd(c, timeout_ms, prefix, fn, ctx, e, sizeof(e));
    if (err && err_size) snprintf(err, err_size, "%s", e);
    if (r == 0 && m.present && ++m.timeouts >= 3) {
        fprintf(stderr, "blackhand-modem: no answer to three commands; looking again\n");
        m.present = 0;
        snprintf(m.error, sizeof(m.error), "modem stopped answering");
        at_close();
    }
    if (r != 0) m.timeouts = 0;
    return r;
}

static int simple(const char *c, int timeout_ms) { return cmd(c, timeout_ms, NULL, NULL, NULL, NULL, 0); }

static void copy_line(const char *line, void *ctx) { snprintf((char *)ctx, 128, "%s", line); }

/* ── bring-up ── */

static void press_power_key(void) {
    struct gpiohandle_request rq;
    struct gpiohandle_data d = {{0}};
    int chip = open("/dev/gpiochip0", O_RDWR | O_CLOEXEC);
    if (chip < 0) return;
    memset(&rq, 0, sizeof(rq));
    rq.lineoffsets[0] = PWRKEY_GPIO;
    rq.lines = 1;
    rq.flags = GPIOHANDLE_REQUEST_OUTPUT;
    rq.default_values[0] = 1;
    snprintf(rq.consumer_label, sizeof(rq.consumer_label), "modem-pwrkey");
    if (ioctl(chip, GPIO_GET_LINEHANDLE_IOCTL, &rq) == 0) {
        usleep(600 * 1000);   /* on needs >= 0.5 s; off needs 2.5 s, so this never turns it off */
        ioctl(rq.fd, GPIOHANDLE_SET_LINE_VALUES_IOCTL, &d);
        close(rq.fd);
        fprintf(stderr, "blackhand-modem: pressed the power key\n");
    }
    close(chip);
}

static int answers_at(const char *path, int baud) {
    if (at_open(path, baud) != 0) return 0;
    for (int i = 0; i < 2; i++)
        if (at_cmd("AT", 700, NULL, NULL, NULL, NULL, 0) == 1) return 1;
    return 0;
}

static int answers(const char *path) {
    int soft = !strcmp(path, AT_SOFT_PORT);
    if (answers_at(path, soft ? 9600 : 115200)) return 1;
    if (soft && at_open(path, 115200) == 0) {
        /* The modem ships at 115200. The software serial can send that fast
         * but not read it: move the modem to 9600 for good, then look again. */
        for (int i = 0; i < 3; i++) at_cmd("AT+IPREX=9600", 300, NULL, NULL, NULL, NULL, 0);
        if (answers_at(path, 9600)) {
            fprintf(stderr, "blackhand-modem: moved the modem to 9600 baud\n");
            return 1;
        }
    }
    at_close();
    return 0;
}

static int find_port(void) {
    const char *env = getenv("BH_MODEM_PORT");
    if (env && *env) {
        if (answers(env)) { snprintf(m.port, sizeof(m.port), "%s", env); return 1; }
        return 0;
    }
    for (size_t i = 0; i < sizeof(PORTS) / sizeof(PORTS[0]); i++)
        if ((PORTS[i][0] != '/' || access(PORTS[i], F_OK) == 0) && answers(PORTS[i])) {
            snprintf(m.port, sizeof(m.port), "%s", PORTS[i]);
            return 1;
        }
    return 0;
}

static void refresh_sim(void) {
    char line[128] = "", err[96];
    int r = cmd("AT+CPIN?", 5000, "+CPIN:", copy_line, line, err, sizeof(err));
    if (r == 1) snprintf(m.sim, sizeof(m.sim), "%s", parse_cpin(line));
    else if (r < 0) snprintf(m.sim, sizeof(m.sim), "%s", strstr(err, "not inserted") ? "absent" : "locked");
}

/* ── GPS ── */

/* The modem refuses to start GPS that runs, or stop it when it doesn't: then
 * what it says it does counts. */
static int gps_run(int on) {
    char line[128] = "";
    int is = -1;
    if (simple(on ? "AT+CGPS=1" : "AT+CGPS=0", 3000) == 1) return 1;
    return cmd("AT+CGPS?", 2000, "+CGPS:", copy_line, line, NULL, 0) == 1 &&
           sscanf(line, "+CGPS: %d", &is) == 1 && is == on;
}

static void gps_poll(void) {
    char line[128] = "";
    if (cmd("AT+CGPSINFO", 2000, "+CGPSINFO:", copy_line, line, NULL, 0) == 1 && parse_gps(line, &gps.fix) == 0) {
        gps.have = 1;
        gps.seen = mono();
    }
}

static void configure(void) {
    simple("ATE0", 1000);
    simple("AT+CMEE=2", 1000);              /* errors in words */
    simple("AT+CLIP=1", 1000);              /* the caller's number */
    simple("AT+CMGF=0", 1000);              /* SMS as PDUs */
    simple("AT+CPMS=\"ME\",\"ME\",\"ME\"", 5000);
    simple("AT+CNMI=2,1,0,0,0", 1000);      /* new SMS: kept in memory, +CMTI says where */
    simple("AT+COPS=3,0", 1000);            /* the operator by name */
    simple("AT+CSDVC=3", 1000);             /* idle: the loudspeaker, for ringing; calls start on the earpiece */
    simple("AT+CMUT=0", 1000);
    /* shortcut: which of these the SIM7600G-H has is unconfirmed; with neither, no sound. */
    m.tone = simple("AT+CLDTMF=?", 1000) == 1 ? 1 : simple("AT+CTTS=?", 1000) == 1 ? 2 : 0;
    fprintf(stderr, "blackhand-modem: ring with %s\n", m.tone == 1 ? "AT+CLDTMF" : m.tone == 2 ? "AT+CTTS" : "nothing");
    m.level = -1;
    m.speech = 0;
    if (!gps_run(gps.on)) memset(&gps, 0, sizeof(gps));
    refresh_sim();
    m.reconfigure = 0;
    m.sync_inbox = m.poll_calls = 1;
    m.next_net = 0;
}

static void bring_up(void) {
    long now = mono();
    if (now < m.next_bringup) return;
    m.next_bringup = now + 30;
    if (!find_port()) {
        /* Not powered: press the key, at most once in five minutes. The
         * modem takes about 15 s to boot; the next tries find it. */
        if (!m.last_pwrkey || now - m.last_pwrkey >= 300) {
            press_power_key();
            m.last_pwrkey = now;
            m.next_bringup = now + 20;
        }
        snprintf(m.error, sizeof(m.error), "modem not answering");
        return;
    }
    fprintf(stderr, "blackhand-modem: modem on %s\n", m.port);
    m.present = 1;
    m.timeouts = 0;
    m.error[0] = '\0';
    configure();
}

/* ── network ── */

static void refresh_network(void) {
    char line[128] = "";
    if (strcmp(m.sim, "ready")) { refresh_sim(); return; }
    if (cmd("AT+CSQ", 2000, "+CSQ:", copy_line, line, NULL, 0) == 1) m.bars = parse_csq_bars(line);
    line[0] = '\0';
    /* A lost answer keeps what was known: -1 until one comes. */
    int reg = cmd("AT+CREG?", 2000, "+CREG:", copy_line, line, NULL, 0) == 1 ? parse_creg(line) : -1;
    line[0] = '\0';
    if (reg <= 0) reg = cmd("AT+CEREG?", 2000, "+CEREG:", copy_line, line, NULL, 0) == 1 ? parse_creg(line) : -1;
    if (reg >= 0) m.reg = reg;
    line[0] = '\0';
    if (cmd("AT+COPS?", 5000, "+COPS:", copy_line, line, NULL, 0) == 1) parse_cops(line, m.op, sizeof(m.op));
}

/* ── calls ── */

static void call_reset(void) {
    memset(&call, 0, sizeof(call));
}

struct clcc { int found, state, dir; char number[32]; };

static void on_clcc(const char *line, void *ctx) {
    struct clcc *c = ctx;
    int id, dir, state, mode;
    char number[32];
    if (c->found || parse_clcc(line, &id, &dir, &state, &mode, number, sizeof(number)) || mode != 0) return;
    c->found = 1;
    c->state = state;
    c->dir = dir;
    snprintf(c->number, sizeof(c->number), "%s", number);
}

static void call_ended(void) {
    const char *outcome = call_outcome(call.incoming, call.was_active, call.hung_up_by_us, call.last_result);
    int duration = call.was_active ? (int)(time(NULL) - call.active_since) : 0;
    fprintf(stderr, "blackhand-modem: call %s %s ended: %s, %d s\n",
            call.incoming ? "from" : "to", call.number, outcome, duration);
    storage_record_call(call.number, call.incoming ? "in" : "out", outcome, call.started, duration);
    call_reset();
    simple("AT+CSDVC=3", 1000);   /* back to the loudspeaker for ringing, unmuted */
    simple("AT+CMUT=0", 1000);
}

static int set_level(int level) {
    char c[16];
    snprintf(c, sizeof(c), "AT+CLVL=%d", level);
    if (m.level != level && simple(c, 2000) == 1) m.level = level;
    return m.level == level;
}

/* Ringing, or the new-SMS beep, on the loudspeaker. */
static void alert(int ring) {
    char c[32];
    int ringer = storage_ringer();
    if (!ringer) return;
    if (m.tone == 2 && m.speech != ringer) {   /* speech has a volume of its own */
        snprintf(c, sizeof(c), "AT+CTTSPARAM=1,%d,0,1,1", ringer);
        if (simple(c, 2000) == 1) m.speech = ringer;
    }
    set_level(ringer * 2 - 1);
    if (m.tone == 1) simple(ring ? "AT+CLDTMF=10,\"1\"" : "AT+CLDTMF=2,\"#\"", 2000);
    else if (m.tone == 2) simple(ring ? "AT+CTTS=2,\"incoming call\"" : "AT+CTTS=2,\"new message\"", 2000);
}

static void poll_calls(void) {
    struct clcc c = {0};
    m.poll_calls = 0;
    if (cmd("AT+CLCC", 3000, "+CLCC:", on_clcc, &c, NULL, 0) != 1) return;
    if (!c.found) {
        if (call.active) call_ended();
        return;
    }
    if (!call.active) {
        call.active = 1;
        call.incoming = c.dir == 1;
        call.started = time(NULL);
    }
    if (c.number[0]) snprintf(call.number, sizeof(call.number), "%s", c.number);
    call.state = c.state;
    if (c.state == 0 && !call.was_active) {
        call.was_active = 1;
        call.active_since = time(NULL);
    }
}

/* ── SMS in ── */

static struct {
    int index;
    sms_part part;
    int done;
} inbox[INBOX_MAX];
static int inbox_n, inbox_pending = -1, inbox_more;
static int unreadable[INBOX_MAX], unreadable_n;
static int was_unreadable[INBOX_MAX], was_unreadable_n;   /* at the last look */

static void on_cmgl(const char *line, void *ctx) {
    (void)ctx;
    int idx = parse_cmgl_index(line);
    if (idx >= 0) { inbox_pending = idx; return; }
    if (inbox_pending < 0) return;
    if (inbox_n == INBOX_MAX) { inbox_more = 1; inbox_pending = -1; return; }
    if (pdu_decode(line, &inbox[inbox_n].part) == 0) {
        inbox[inbox_n].index = inbox_pending;
        inbox[inbox_n].done = 0;
        inbox_n++;
    } else if (unreadable_n < INBOX_MAX) {
        unreadable[unreadable_n++] = inbox_pending;   /* deleted once the list has ended */
    }
    inbox_pending = -1;
}

/* Append s to body, cutting only between UTF-8 characters. */
static void body_add(char *body, size_t *len, const char *s) {
    size_t n = strlen(s);
    if (*len + n > SMS_BODY_MAX) {
        n = SMS_BODY_MAX - *len;
        while (n && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    }
    memcpy(body + *len, s, n);
    *len += n;
    body[*len] = '\0';
}

static void store_group(int first) {
    static char body[SMS_BODY_MAX + 1];
    sms_part *p = &inbox[first].part;
    int members[INBOX_MAX], n = 0, have[256] = {0};
    size_t len = 0;
    long oldest = p->ts;

    for (int i = first; i < inbox_n; i++) {
        sms_part *q = &inbox[i].part;
        if (inbox[i].done || (p->total == 1 && i != first) ||   /* a whole message is its own group */
            q->total != p->total || q->ref != p->ref || strcmp(q->sender, p->sender)) continue;
        if (p->total > 1 && have[q->seq]) { inbox[i].done = 1; members[n++] = i; continue; }   /* a duplicate part */
        have[q->seq] = i + 1;
        members[n++] = i;
        if (q->ts < oldest) oldest = q->ts;
    }
    int missing = 0;
    for (int s = 1; s <= p->total; s++) missing += !have[s];
    /* Parts can come minutes apart; after a day the rest isn't coming. */
    if (missing && time(NULL) - oldest < 24 * 3600) {
        for (int k = 0; k < n; k++) inbox[members[k]].done = 1;
        return;
    }
    body[0] = '\0';
    for (int s = 1; s <= p->total; s++)
        body_add(body, &len, have[s] ? inbox[have[s] - 1].part.text : "[...]");

    int saved = storage_record_sms(p->sender, "in", body, oldest) == 0;
    m.beep |= saved;
    for (int k = 0; k < n; k++) {
        inbox[members[k]].done = 1;
        if (saved) {
            char del[32];
            snprintf(del, sizeof(del), "AT+CMGD=%d", inbox[members[k]].index);
            simple(del, 5000);
        }
    }
    if (!saved) {
        sms_unsaved++;
        fprintf(stderr, "blackhand-modem: SMS from %s kept in the modem: storage refused it\n", p->sender);
    }
}

static void sync_inbox(void) {
    m.sync_inbox = 0;
    m.next_inbox = mono() + 600;
    inbox_n = 0;
    inbox_pending = -1;
    inbox_more = unreadable_n = 0;
    if (cmd("AT+CMGL=4", 20000, "+CMGL:", on_cmgl, NULL, NULL, 0) != 1) return;
    /* Not a message we can read (a status report, or damaged): it would sit
     * in memory forever, so it goes, but only when a second look agrees: one
     * lost character on the line looks the same. */
    for (int i = 0; i < unreadable_n; i++) {
        int twice = 0;
        for (int k = 0; k < was_unreadable_n; k++) twice |= was_unreadable[k] == unreadable[i];
        if (!twice) { m.next_inbox = mono() + 30; continue; }
        char del[32];
        fprintf(stderr, "blackhand-modem: deleting unreadable SMS %d\n", unreadable[i]);
        snprintf(del, sizeof(del), "AT+CMGD=%d", unreadable[i]);
        simple(del, 5000);
    }
    memcpy(was_unreadable, unreadable, sizeof(unreadable));
    was_unreadable_n = unreadable_n;
    sms_unsaved = 0;
    for (int i = 0; i < inbox_n; i++)
        if (!inbox[i].done) store_group(i);
    if (inbox_more) m.sync_inbox = 1;
    if (m.beep && !call.active) alert(0);
    m.beep = 0;
}

/* ── SMS out ── */

static void send_outbox(void) {
    static char hex[SMS_PARTS_MAX][PDU_HEX_MAX];
    int len[SMS_PARTS_MAX];
    char err[96] = "";
    int parts = pdu_encode(outbox[0].number, outbox[0].body, sms_ref, hex, len);

    while (parts > 0 && outbox[0].next_part < parts) {
        int r = at_send_pdu(len[outbox[0].next_part], hex[outbox[0].next_part], err, sizeof(err));
        if (r != 1) break;
        outbox[0].next_part++;
    }
    if (parts > 0 && outbox[0].next_part == parts) {
        sms_error[0] = '\0';
        storage_record_sms(outbox[0].number, "out", outbox[0].body, 0);
    } else if (parts > 0 && ++outbox[0].tries < 3) {
        return;   /* again next tick, from the part that failed */
    } else {
        snprintf(sms_error, sizeof(sms_error), "not sent to %s: %s", outbox[0].number,
                 err[0] ? err : "no answer");
        fprintf(stderr, "blackhand-modem: SMS %s\n", sms_error);
    }
    sms_ref++;
    memmove(&outbox[0], &outbox[1], sizeof(outbox[0]) * (size_t)(--outbox_n));
}

/* ── the periodic work ── */

void modem_tick(void) {
    if (!m.present) { bring_up(); return; }
    if (m.reconfigure) configure();
    long now = mono();
    /* Once a second in a call: each look keeps requests waiting. */
    if (m.poll_calls || (call.active && now >= m.next_calls)) {
        m.next_calls = now + 1;
        poll_calls();
    }
    if (call.active && call.incoming && call.state == 4 && now >= m.next_ring) {
        m.next_ring = now + 3;
        alert(1);
    }
    if (m.present && now >= m.next_net && !call.active) {
        m.next_net = now + 10;
        refresh_network();
    }
    if (m.present && gps.on && now >= m.next_gps && !call.active) {   /* works without a SIM */
        m.next_gps = now + 2;
        gps_poll();
    }
    if (!m.present || strcmp(m.sim, "ready")) return;
    if (m.sync_inbox || now >= m.next_inbox) sync_inbox();
    if (m.present && outbox_n && !call.active) send_outbox();
}

void modem_urc(const char *line, void *ctx) {
    (void)ctx;
    if (!strcmp(line, "RING") || !strncmp(line, "+CLIP:", 6) || !strncmp(line, "VOICE CALL:", 11) ||
        !strncmp(line, "+CLCC:", 6) || !strncmp(line, "MISSED_CALL", 11)) {
        m.poll_calls = 1;
        if (!strncmp(line, "+CLIP:", 6) && !call.active) {
            /* A ring too short for AT+CLCC to see still counts as missed. */
            const char *q = strchr(line, '"');
            call.active = 1;
            call.incoming = 1;
            call.state = 4;
            call.started = time(NULL);
            if (q) sscanf(q + 1, "%31[^\"]", call.number);
        }
    } else if (!strcmp(line, "NO CARRIER") || !strcmp(line, "BUSY") || !strcmp(line, "NO ANSWER")) {
        snprintf(call.last_result, sizeof(call.last_result), "%s", line);
        m.poll_calls = 1;
    } else if (is_cmti(line)) {
        m.sync_inbox = 1;
    } else if (!strncmp(line, "+CPIN:", 6)) {
        snprintf(m.sim, sizeof(m.sim), "%s", parse_cpin(line));
        if (!strcmp(m.sim, "ready")) m.sync_inbox = 1;
    } else if (!strcmp(line, "RDY")) {
        m.reconfigure = 1;   /* the modem restarted on its own: its settings are gone */
    }
}

/* ── status and actions ── */

cJSON *modem_status(void) {
    static const char *const states[] = {"active", "held", "dialing", "alerting", "incoming", "waiting"};
    cJSON *s = cJSON_CreateObject(), *c = cJSON_CreateObject(), *g = cJSON_CreateObject();
    cJSON_AddBoolToObject(s, "present", m.present);
    cJSON_AddStringToObject(s, "port", m.present ? m.port : "");
    cJSON_AddStringToObject(s, "error", m.present ? "" : m.error);
    cJSON_AddStringToObject(s, "sim", m.present ? m.sim : "");
    cJSON_AddBoolToObject(s, "registered", m.present && m.reg != 0);
    cJSON_AddBoolToObject(s, "roaming", m.present && m.reg == 2);
    cJSON_AddStringToObject(s, "operator", m.present ? m.op : "");
    cJSON_AddNumberToObject(s, "signal", m.present ? m.bars : 0);
    cJSON_AddStringToObject(c, "state", call.active ? states[call.state] : "idle");
    cJSON_AddStringToObject(c, "number", call.number);
    cJSON_AddBoolToObject(c, "incoming", call.active && call.incoming);
    cJSON_AddNumberToObject(c, "seconds", call.was_active ? (double)(time(NULL) - call.active_since) : 0);
    cJSON_AddBoolToObject(c, "muted", call.muted);
    cJSON_AddBoolToObject(c, "speaker", call.speaker);
    cJSON_AddItemToObject(s, "call", c);
    cJSON_AddBoolToObject(g, "on", m.present && gps.on);
    cJSON_AddNumberToObject(g, "seconds", gps.on ? (double)(mono() - gps.since) : 0);
    if (gps.have) {
        cJSON_AddNumberToObject(g, "age", (double)(mono() - gps.seen));
        cJSON_AddNumberToObject(g, "lat", gps.fix.lat);
        cJSON_AddNumberToObject(g, "lon", gps.fix.lon);
        cJSON_AddNumberToObject(g, "altitude", gps.fix.altitude);
        cJSON_AddNumberToObject(g, "speed", gps.fix.speed);
    }
    cJSON_AddItemToObject(s, "gps", g);
    cJSON_AddNumberToObject(s, "sms_queued", outbox_n);
    cJSON_AddStringToObject(s, "sms_error", sms_error);
    cJSON_AddNumberToObject(s, "sms_unsaved", sms_unsaved);
    cJSON_AddBoolToObject(s, "storage_error", storage_write_failed());
    return s;
}

static const char *ready(void) {
    if (!m.present) return "no modem";
    if (strcmp(m.sim, "ready")) return "SIM not ready";
    return NULL;
}

const char *modem_sim_unlock(const char *pin) {
    static char err[96];
    char c[32];
    size_t n = pin ? strlen(pin) : 0;
    if (!m.present) return "no modem";
    if (n < 4 || n > 8 || strspn(pin, "0123456789") != n) return "a PIN is 4 to 8 digits";
    snprintf(c, sizeof(c), "AT+CPIN=\"%s\"", pin);
    if (cmd(c, 10000, NULL, NULL, NULL, err, sizeof(err)) != 1) return err[0] ? err : "no answer";
    refresh_sim();
    configure();   /* SMS and network settings need the SIM */
    return NULL;
}

const char *modem_dial(const char *number) {
    static char err[96];
    char c[48];
    size_t n = number ? strlen(number) : 0, start = n && number[0] == '+';
    const char *why = ready();
    if (why) return why;
    if (call.active) return "already in a call";
    if (n - start < 1 || n > 32 || strspn(number + start, "0123456789*#") != n - start) return "bad number";
    snprintf(c, sizeof(c), "ATD%s;", number);
    simple("AT+CSDVC=1", 1000);   /* the earpiece */
    set_level(call_level);
    if (cmd(c, 30000, NULL, NULL, NULL, err, sizeof(err)) != 1) return err[0] ? err : "no answer";
    call_reset();
    call.active = 1;
    call.state = 2;
    call.started = time(NULL);
    snprintf(call.number, sizeof(call.number), "%s", number);
    m.poll_calls = 1;
    return NULL;
}

const char *modem_answer(void) {
    static char err[96];
    if (!m.present) return "no modem";
    if (!call.active || !call.incoming || call.state != 4) return "no incoming call";
    simple("AT+CSDVC=1", 1000);   /* off the ringing loudspeaker, onto the earpiece */
    set_level(call_level);
    if (cmd("ATA", 20000, NULL, NULL, NULL, err, sizeof(err)) != 1) return err[0] ? err : "no answer";
    m.poll_calls = 1;
    return NULL;
}

const char *modem_hangup(void) {
    static char err[96];
    if (!m.present) return "no modem";
    if (!call.active) return "no call";
    if (cmd("AT+CHUP", 10000, NULL, NULL, NULL, err, sizeof(err)) != 1) return err[0] ? err : "no answer";
    call.hung_up_by_us = 1;
    m.poll_calls = 1;
    return NULL;
}

const char *modem_dtmf(const char *digits) {
    static char err[96];
    size_t n = digits ? strlen(digits) : 0;
    if (!m.present) return "no modem";
    if (!call.active || call.state != 0) return "no active call";
    if (n < 1 || n > 32 || strspn(digits, "0123456789*#ABCD") != n) return "bad digits";
    for (size_t i = 0; i < n; i++) {
        char c[16];
        snprintf(c, sizeof(c), "AT+VTS=%c", digits[i]);
        if (cmd(c, 5000, NULL, NULL, NULL, err, sizeof(err)) != 1) return err[0] ? err : "no answer";
    }
    return NULL;
}

static const char *set(const char *c, int *flag, int value) {
    static char err[96];
    if (!m.present) return "no modem";
    if (cmd(c, 2000, NULL, NULL, NULL, err, sizeof(err)) != 1) return err[0] ? err : "no answer";
    if (flag) *flag = value;
    return NULL;
}

const char *modem_mute(int on) { return set(on ? "AT+CMUT=1" : "AT+CMUT=0", &call.muted, on); }
const char *modem_speaker(int on) { return set(on ? "AT+CSDVC=3" : "AT+CSDVC=1", &call.speaker, on); }

const char *modem_volume(int level) {
    if (level < 0 || level > 5) return "volume is 0 to 5";
    if (!m.present) return "no modem";
    if (!set_level(level)) return "no answer";
    call_level = level;
    return NULL;
}

const char *modem_sms_send(const char *number, const char *body) {
    static char hex[SMS_PARTS_MAX][PDU_HEX_MAX];
    int len[SMS_PARTS_MAX];
    const char *why = ready();
    if (why) return why;
    if (!body || strlen(body) > SMS_BODY_MAX) return "message too long";
    if (pdu_encode(number, body, 0, hex, len) < 0) return "bad number, or message too long";
    if (outbox_n == OUTBOX_MAX) return "too many messages waiting";
    snprintf(outbox[outbox_n].number, sizeof(outbox[0].number), "%s", number);
    snprintf(outbox[outbox_n].body, sizeof(outbox[0].body), "%s", body);
    outbox[outbox_n].next_part = outbox[outbox_n].tries = 0;
    outbox_n++;
    return NULL;
}

const char *modem_gps(int on) {
    if (on && !m.present) return "no modem";
    if (m.present && !gps_run(on)) return "the modem refused";
    if (on == gps.on) return NULL;
    memset(&gps, 0, sizeof(gps));   /* turning it off forgets the position */
    gps.on = on;
    gps.since = mono();
    m.next_gps = 0;
    return NULL;
}

static void add_line(const char *line, void *ctx) {
    cJSON_AddItemToArray((cJSON *)ctx, cJSON_CreateString(line));
}

cJSON *modem_raw(const char *c, const char **why) {
    static char err[96];
    if (!m.present) { *why = "no modem"; return NULL; }
    if (!c || strncasecmp(c, "AT", 2) || strlen(c) > 200 || strpbrk(c, "\r\n\x1a\x1b")) {
        *why = "not an AT command";
        return NULL;
    }
    cJSON *lines = cJSON_CreateArray();
    int r = cmd(c, 30000, "", add_line, lines, err, sizeof(err));
    cJSON_AddItemToArray(lines, cJSON_CreateString(r == 1 ? "OK" : r < 0 ? err : "(no answer)"));
    return lines;
}
