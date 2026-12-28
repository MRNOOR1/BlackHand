/*
 * pdu.c: SMS-DELIVER decoding and SMS-SUBMIT encoding (see pdu.h).
 * Everything decoded comes from the network: every length is checked
 * against what is really there before it is used.
 */
#define _DEFAULT_SOURCE   /* timegm */
#include "pdu.h"

#include <string.h>
#include <time.h>

/* The GSM 7-bit default alphabet (23.038 6.2.1), as Unicode. 0x1B is the
 * escape to the extension table below. */
static const uint16_t gsm7[128] = {
    '@', 0xA3, '$', 0xA5, 0xE8, 0xE9, 0xF9, 0xEC, 0xF2, 0xC7, '\n', 0xD8, 0xF8, '\r', 0xC5, 0xE5,
    0x394, '_', 0x3A6, 0x393, 0x39B, 0x3A9, 0x3A0, 0x3A8, 0x3A3, 0x398, 0x39E, 0x1B, 0xC6, 0xE6, 0xDF, 0xC9,
    ' ', '!', '"', '#', 0xA4, '%', '&', '\'', '(', ')', '*', '+', ',', '-', '.', '/',
    '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', ':', ';', '<', '=', '>', '?',
    0xA1, 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O',
    'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z', 0xC4, 0xD6, 0xD1, 0xDC, 0xA7,
    0xBF, 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o',
    'p', 'q', 'r', 's', 't', 'u', 'v', 'w', 'x', 'y', 'z', 0xE4, 0xF6, 0xF1, 0xFC, 0xE0,
};
static const struct { uint8_t code; uint16_t cp; } gsm7_ext[] = {
    {0x0A, 0x0C}, {0x14, '^'}, {0x28, '{'}, {0x29, '}'}, {0x2F, '\\'},
    {0x3C, '['}, {0x3D, '~'}, {0x3E, ']'}, {0x40, '|'}, {0x65, 0x20AC},
};
#define N_EXT (sizeof(gsm7_ext) / sizeof(gsm7_ext[0]))

/* ── UTF-8 ── */

/* The next code point of *s, U+FFFD for a bad byte; 0 at the end. */
static uint32_t utf8_next(const unsigned char **s) {
    const unsigned char *p = *s;
    uint32_t cp;
    int n;
    if (!*p) return 0;
    if (*p < 0x80) { *s = p + 1; return *p; }
    if ((*p & 0xE0) == 0xC0) { cp = *p & 0x1F; n = 1; }
    else if ((*p & 0xF0) == 0xE0) { cp = *p & 0x0F; n = 2; }
    else if ((*p & 0xF8) == 0xF0) { cp = *p & 0x07; n = 3; }
    else { *s = p + 1; return 0xFFFD; }
    for (int i = 1; i <= n; i++) {
        if ((p[i] & 0xC0) != 0x80) { *s = p + i; return 0xFFFD; }
        cp = cp << 6 | (p[i] & 0x3F);
    }
    *s = p + n + 1;
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) return 0xFFFD;
    return cp;
}

/* Append cp to out (NUL-terminated, `size` bytes), whole or not at all. */
static void utf8_put(char *out, size_t size, size_t *len, uint32_t cp) {
    char b[4];
    size_t n;
    if (cp < 0x80) { b[0] = (char)cp; n = 1; }
    else if (cp < 0x800) { b[0] = (char)(0xC0 | cp >> 6); b[1] = (char)(0x80 | (cp & 0x3F)); n = 2; }
    else if (cp < 0x10000) {
        b[0] = (char)(0xE0 | cp >> 12); b[1] = (char)(0x80 | (cp >> 6 & 0x3F));
        b[2] = (char)(0x80 | (cp & 0x3F)); n = 3;
    } else {
        b[0] = (char)(0xF0 | cp >> 18); b[1] = (char)(0x80 | (cp >> 12 & 0x3F));
        b[2] = (char)(0x80 | (cp >> 6 & 0x3F)); b[3] = (char)(0x80 | (cp & 0x3F)); n = 4;
    }
    if (*len + n >= size) return;
    memcpy(out + *len, b, n);
    *len += n;
    out[*len] = '\0';
}

/* ── GSM 7-bit ── */

/* Septets `cp` takes in GSM 7-bit (1, or 2 with the escape), codes in c[];
 * 0 if it has none. */
static int gsm7_code(uint32_t cp, uint8_t c[2]) {
    for (int i = 0; i < 128; i++)
        if (gsm7[i] == cp && i != 0x1B) { c[0] = (uint8_t)i; return 1; }
    for (size_t i = 0; i < N_EXT; i++)
        if (gsm7_ext[i].cp == cp) { c[0] = 0x1B; c[1] = gsm7_ext[i].code; return 2; }
    return 0;
}

/* n septets from packed octets; the caller checks n * 7 bits fit in len. */
static void unpack7(const uint8_t *in, size_t len, int n, uint8_t *out) {
    for (int i = 0; i < n; i++) {
        size_t bit = (size_t)i * 7, byte = bit / 8;
        unsigned shift = bit % 8, v = in[byte] >> shift;
        if (shift > 1 && byte + 1 < len) v |= (unsigned)in[byte + 1] << (8 - shift);
        out[i] = v & 0x7F;
    }
}

static void gsm7_to_utf8(const uint8_t *s, int n, char *out, size_t size) {
    size_t len = 0;
    out[0] = '\0';
    for (int i = 0; i < n; i++) {
        if (s[i] != 0x1B) { utf8_put(out, size, &len, gsm7[s[i]]); continue; }
        if (++i == n) break;
        uint32_t cp = gsm7[s[i]];   /* an unknown escape shows the plain character */
        for (size_t k = 0; k < N_EXT; k++)
            if (gsm7_ext[k].code == s[i]) cp = gsm7_ext[k].cp;
        utf8_put(out, size, &len, cp);
    }
}

/* ── decoding ── */

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int bcd(uint8_t b) { return (b & 0x0F) * 10 + (b >> 4); }

/* SCTS: 7 octets of swapped BCD, the last the zone in quarter hours. */
static long scts_time(const uint8_t *t) {
    struct tm tm = {0};
    tm.tm_year = 100 + bcd(t[0]);
    tm.tm_mon = bcd(t[1]) - 1;
    tm.tm_mday = bcd(t[2]);
    tm.tm_hour = bcd(t[3]);
    tm.tm_min = bcd(t[4]);
    tm.tm_sec = bcd(t[5]);
    int quarters = (t[6] & 0x07) * 10 + (t[6] >> 4);
    if (t[6] & 0x08) quarters = -quarters;
    return (long)timegm(&tm) - quarters * 15L * 60;
}

int pdu_decode(const char *hex, sms_part *o) {
    uint8_t b[200], sept[160];
    size_t n = hex ? strlen(hex) : 0, len = n / 2, p = 0;

    memset(o, 0, sizeof(*o));
    if (n < 2 || n % 2 || len > sizeof(b)) return -1;
    for (size_t i = 0; i < len; i++) {
        int hi = hexval(hex[2 * i]), lo = hexval(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return -1;
        b[i] = (uint8_t)(hi << 4 | lo);
    }
#define NEED(k) do { if (p + (k) > len) return -1; } while (0)
    NEED(1); p += 1 + b[p];                         /* SMSC */
    NEED(1); uint8_t fo = b[p++];
    if ((fo & 0x03) != 0) return -1;                /* not a DELIVER */
    NEED(2); unsigned oa_len = b[p], oa_type = b[p + 1]; p += 2;
    size_t oa_octets = (oa_len + 1) / 2;
    if (oa_len > 22) return -1;
    NEED(oa_octets);
    if ((oa_type & 0x70) == 0x50) {                 /* a name, GSM 7-bit */
        int ns = (int)(oa_len * 4 / 7);
        unpack7(b + p, oa_octets, ns, sept);
        gsm7_to_utf8(sept, ns, o->sender, sizeof(o->sender));
        o->alpha = 1;
    } else {
        size_t k = 0;
        if ((oa_type & 0x70) == 0x10) o->sender[k++] = '+';
        for (unsigned i = 0; i < oa_len && k + 1 < sizeof(o->sender); i++) {
            unsigned d = i & 1 ? b[p + i / 2] >> 4 : b[p + i / 2] & 0x0F;
            if (d < 10) o->sender[k++] = (char)('0' + d);
            else if (d == 0x0A) o->sender[k++] = '*';
            else if (d == 0x0B) o->sender[k++] = '#';
        }
        o->sender[k] = '\0';
    }
    p += oa_octets;
    NEED(10);
    uint8_t dcs = b[p + 1];
    o->ts = scts_time(b + p + 2);
    unsigned udl = b[p + 9];
    p += 10;
    const uint8_t *ud = b + p;
    size_t ud_len = len - p;

    int alphabet;                                   /* 0 GSM 7-bit, 1 8-bit, 2 UCS-2 */
    if (!(dcs & 0x80)) alphabet = dcs & 0x20 ? 1 : (dcs >> 2 & 3) == 3 ? 1 : dcs >> 2 & 3;
    else if ((dcs & 0xF0) == 0xF0) alphabet = dcs & 0x04 ? 1 : 0;
    else if ((dcs & 0xF0) == 0xE0) alphabet = 2;
    else if ((dcs & 0xE0) == 0xC0) alphabet = 0;
    else alphabet = 1;

    size_t hdr = 0;
    o->total = o->seq = 1;
    if (fo & 0x40) {                                /* a user data header */
        if (ud_len < 1 || (size_t)ud[0] + 1 > ud_len) return -1;
        hdr = (size_t)ud[0] + 1;
        for (size_t i = 1; i + 2 <= hdr;) {
            size_t iel = ud[i + 1];
            if (i + 2 + iel > hdr) return -1;
            if (ud[i] == 0x00 && iel == 3) {
                o->ref = ud[i + 2]; o->total = ud[i + 3]; o->seq = ud[i + 4];
            } else if (ud[i] == 0x08 && iel == 4) {
                o->ref = ud[i + 2] << 8 | ud[i + 3]; o->total = ud[i + 4]; o->seq = ud[i + 5];
            }
            i += 2 + iel;
        }
        if (o->total < 1 || o->seq < 1 || o->seq > o->total) o->total = o->seq = 1;
    }

    if (alphabet == 0) {
        size_t skip = (hdr * 8 + 6) / 7;
        if (udl > 160 || ((size_t)udl * 7 + 7) / 8 > ud_len || skip > udl) return -1;
        unpack7(ud, ud_len, (int)udl, sept);
        gsm7_to_utf8(sept + skip, (int)(udl - skip), o->text, sizeof(o->text));
    } else {
        if (udl > 140 || udl > ud_len || hdr > udl) return -1;
        const uint8_t *d = ud + hdr;
        size_t dn = udl - hdr, tl = 0;
        o->text[0] = '\0';
        for (size_t i = 0; alphabet == 1 && i < dn; i++)   /* 8-bit: shown as Latin-1 */
            utf8_put(o->text, sizeof(o->text), &tl, d[i]);
        for (size_t i = 0; alphabet == 2 && i + 1 < dn; i += 2) {
            uint32_t u = (uint32_t)d[i] << 8 | d[i + 1];
            if (u >= 0xD800 && u < 0xDC00 && i + 3 < dn) {
                uint32_t lo = (uint32_t)d[i + 2] << 8 | d[i + 3];
                if (lo >= 0xDC00 && lo < 0xE000) {
                    u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                    i += 2;
                }
            }
            if (u >= 0xD800 && u < 0xE000) u = 0xFFFD;
            utf8_put(o->text, sizeof(o->text), &tl, u);
        }
    }
    return 0;
#undef NEED
}

/* ── encoding ── */

#define CPS_MAX (SMS_PARTS_MAX * 153 + 1)

static void put_hex(char *out, const uint8_t *b, size_t n) {
    static const char d[] = "0123456789ABCDEF";
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = d[b[i] >> 4];
        out[2 * i + 1] = d[b[i] & 0x0F];
    }
    out[2 * n] = '\0';
}

int pdu_encode(const char *number, const char *text, uint8_t ref,
               char hex[SMS_PARTS_MAX][PDU_HEX_MAX], int tpdu_len[SMS_PARTS_MAX]) {
    static uint32_t cps[CPS_MAX];
    static uint8_t units[CPS_MAX];     /* septets (GSM) or UTF-16 units (UCS-2) each takes */
    const unsigned char *s = (const unsigned char *)text;
    const char *digits = number && number[0] == '+' ? number + 1 : number;
    size_t nd = digits ? strlen(digits) : 0, n = 0;
    uint8_t c[2];
    int gsm = 1;

    if (nd < 1 || nd > 20 || strspn(digits, "0123456789") != nd || !text) return -1;
    for (uint32_t cp; (cp = utf8_next(&s));) {
        if (n == CPS_MAX) return -1;
        cps[n++] = cp;
    }
    for (size_t i = 0; i < n && gsm; i++) gsm = gsm7_code(cps[i], c) != 0;
    size_t total = 0;
    for (size_t i = 0; i < n; i++) {
        units[i] = (uint8_t)(gsm ? gsm7_code(cps[i], c) : cps[i] > 0xFFFF ? 2 : 1);
        total += units[i];
    }

    size_t single = gsm ? 160 : 70, per = gsm ? 153 : 67;
    size_t starts[SMS_PARTS_MAX + 1];
    int parts = 0;
    if (total <= single) {
        starts[parts++] = 0;
    } else {
        for (size_t i = 0, used = per; i < n; i++) {   /* a character is never split */
            if (used + units[i] > per) {
                if (parts == SMS_PARTS_MAX) return -1;
                starts[parts++] = i;
                used = 0;
            }
            used += units[i];
        }
    }
    if (parts == 0) starts[parts++] = 0;   /* empty text: one empty SMS */
    starts[parts] = n;

    for (int k = 0; k < parts; k++) {
        uint8_t tp[180], ud[140] = {0}, hdr[6] = {5, 0, 3, ref, (uint8_t)parts, (uint8_t)(k + 1)};
        size_t t = 0, ul = 0, udl;
        int multi = parts > 1;

        tp[t++] = (uint8_t)(0x01 | (multi ? 0x40 : 0));   /* SUBMIT, no validity period */
        tp[t++] = 0;                                      /* message reference: the modem's */
        tp[t++] = (uint8_t)nd;
        tp[t++] = number[0] == '+' ? 0x91 : 0x81;
        for (size_t i = 0; i < nd; i += 2)
            tp[t++] = (uint8_t)((digits[i] - '0') | (i + 1 < nd ? digits[i + 1] - '0' : 0x0F) << 4);
        tp[t++] = 0;                                      /* PID */
        tp[t++] = gsm ? 0x00 : 0x08;                      /* DCS */
        if (gsm) {
            size_t sept = multi ? 7 : 0;                  /* the header takes 7 septets */
            for (size_t i = starts[k]; i < starts[k + 1]; i++) {
                int m = gsm7_code(cps[i], c);
                for (int j = 0; j < m; j++, sept++) {
                    size_t bit = sept * 7;
                    ud[bit / 8] |= (uint8_t)(c[j] << (bit % 8));
                    if (bit % 8 > 1) ud[bit / 8 + 1] |= (uint8_t)(c[j] >> (8 - bit % 8));
                }
            }
            udl = sept;
            ul = (sept * 7 + 7) / 8;
            if (multi) memcpy(ud, hdr, sizeof(hdr));
        } else {
            if (multi) { memcpy(ud, hdr, sizeof(hdr)); ul = sizeof(hdr); }
            for (size_t i = starts[k]; i < starts[k + 1]; i++) {
                uint32_t cp = cps[i];
                if (cp > 0xFFFF) {
                    cp -= 0x10000;
                    uint32_t hi = 0xD800 + (cp >> 10), lo = 0xDC00 + (cp & 0x3FF);
                    ud[ul++] = (uint8_t)(hi >> 8); ud[ul++] = (uint8_t)hi;
                    ud[ul++] = (uint8_t)(lo >> 8); ud[ul++] = (uint8_t)lo;
                } else {
                    ud[ul++] = (uint8_t)(cp >> 8); ud[ul++] = (uint8_t)cp;
                }
            }
            udl = ul;
        }
        tp[t++] = (uint8_t)udl;
        memcpy(tp + t, ud, ul);
        t += ul;
        hex[k][0] = '0'; hex[k][1] = '0';
        put_hex(hex[k] + 2, tp, t);
        tpdu_len[k] = (int)t;
    }
    return parts;
}
