/* SMS PDUs: reference messages decode, encoding matches a known vector,
 * long messages split where they must and come back whole, and nothing
 * malformed is read past its end (run under AddressSanitizer). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pdu.h"

static char hex[SMS_PARTS_MAX][PDU_HEX_MAX];
static int len[SMS_PARTS_MAX];

/* An SMS-SUBMIT from pdu_encode as the SMS-DELIVER the receiver gets. */
static void as_deliver(const char *submit, char *out) {
    const char *p = submit + 2;                       /* SMSC "00" */
    unsigned fo, da_len;
    sscanf(p, "%2x", &fo);
    sscanf(p + 4, "%2x", &da_len);                    /* after fo and MR */
    size_t da_hex = 4 + (da_len + 1) / 2 * 2;         /* length, type, digits */
    const char *da = p + 4, *rest = da + da_hex + 4;  /* PID and DCS follow */
    sprintf(out, "00%02X%.*s%.4s%s%s", (fo & 0x40) | 0x04, (int)da_hex, da, da + da_hex,
            "62210290035140", rest);
}

/* Encode, deliver every part, decode and join in order. */
static int round_trip(const char *text, char *joined) {
    int n = pdu_encode("+4917612345678", text, 7, hex, len);
    char d[PDU_HEX_MAX];
    joined[0] = '\0';
    for (int seq = 1; seq <= n; seq++)
        for (int k = 0; k < n; k++) {
            sms_part p;
            as_deliver(hex[k], d);
            assert(pdu_decode(d, &p) == 0);
            assert(strcmp(p.sender, "+4917612345678") == 0);
            assert(p.total == (n > 1 ? n : 1));
            if (n > 1) assert(p.ref == 7);
            if (p.seq == seq) strcat(joined, p.text);
            assert((int)strlen(hex[k]) == 2 + 2 * len[k]);
        }
    return n;
}

static char *repeat(const char *s, int times, char *out) {
    out[0] = '\0';
    while (times--) strcat(out, s);
    return out;
}

int main(void) {
    sms_part p;
    static char text[8000], back[8000], tmp[8000];

    /* Reference: dreamfabric.com's SMS-DELIVER example. */
    assert(pdu_decode("07911326040000F0040B911346610089F60000208062917314080CC8F71D14969741F977FD07", &p) == 0);
    assert(!strcmp(p.sender, "+31641600986") && !p.alpha && !strcmp(p.text, "How are you?"));
    assert(p.total == 1 && p.seq == 1 && p.ts == 1030390661);

    /* Made by a separate implementation (Python): part 2 of 2, 7-bit with
     * a header and escapes; UCS-2 with an emoji; a sender that is a name. */
    assert(pdu_decode("00440D91947116325476F80000622102900351401A050003420202E061391D44BFBF411BD47BBD498136E51A", &p) == 0);
    assert(!strcmp(p.sender, "+4917612345678") && p.ref == 0x42 && p.total == 2 && p.seq == 2);
    assert(!strcmp(p.text, "part two {ok} \xE2\x82\xAC" "5") && p.ts == 1797755415);
    assert(pdu_decode("00040B912120550521F300086221029003514012041F044004380432043504420020D83DDE00", &p) == 0);
    assert(!strcmp(p.text, "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 \xF0\x9F\x98\x80"));
    assert(pdu_decode("00040ED0D637396C7EBBCB00006221029003514011D9775D0E1ABFC965507A0E8AC96634", &p) == 0);
    assert(p.alpha && !strcmp(p.sender, "Vodafone") && !strcmp(p.text, "Your code is 1234"));

    /* Encoding: the classic "hellohello" septets, a national number. */
    assert(pdu_encode("+31641600986", "hellohello", 0, hex, len) == 1);
    assert(!strcmp(hex[0], "0001000B911346610089F600000AE8329BFD4697D9EC37") && len[0] == 22);
    assert(pdu_encode("0171234567", "hi", 0, hex, len) == 1 && !strncmp(hex[0] + 6, "0A81", 4));

    /* Where 7-bit messages split: 160 in one, 153 a part, an escape never cut. */
    assert(round_trip(repeat("a", 160, text), back) == 1 && !strcmp(back, text));
    assert(round_trip(repeat("a", 161, text), back) == 2 && !strcmp(back, text));
    assert(round_trip(strcat(repeat("a", 152, text), "\xE2\x82\xAC"), back) == 1 && !strcmp(back, text));
    strcat(strcat(repeat("a", 152, text), "\xE2\x82\xAC"), repeat("b", 10, tmp));
    assert(round_trip(text, back) == 2 && !strcmp(back, text));
    assert(pdu_encode("+1", text, 0, hex, len) == 2);
    {   /* part 1 holds the 152 a's alone: the euro (two septets) went to part 2 */
        char d[PDU_HEX_MAX];
        as_deliver(hex[0], d);
        assert(pdu_decode(d, &p) == 0 && !strcmp(p.text, repeat("a", 152, tmp)));
    }
    assert(round_trip(repeat("x", 1530, text), back) == 10 && !strcmp(back, text));
    assert(pdu_encode("+1", repeat("x", 1531, text), 0, hex, len) == -1);

    /* UCS-2: 70 in one, 67 a part, a surrogate pair never cut. */
    assert(round_trip(repeat("\xD0\xB6", 70, text), back) == 1 && !strcmp(back, text));
    assert(round_trip(repeat("\xD0\xB6", 71, text), back) == 2 && !strcmp(back, text));
    strcat(strcat(repeat("\xD0\xB6", 66, text), "\xF0\x9F\x98\x80"), repeat("\xD0\xB6", 10, tmp));
    assert(round_trip(text, back) == 2 && !strcmp(back, text));
    assert(round_trip("", back) == 1 && !strcmp(back, ""));

    /* Bad numbers. */
    assert(pdu_encode("", "x", 0, hex, len) == -1);
    assert(pdu_encode("+", "x", 0, hex, len) == -1);
    assert(pdu_encode("12a4", "x", 0, hex, len) == -1);
    assert(pdu_encode("123456789012345678901", "x", 0, hex, len) == -1);

    /* Malformed: every cut-short copy of a good PDU, bad hex, and noise. */
    const char *good = "00440D91947116325476F80000622102900351401A050003420202E061391D44BFBF411BD47BBD498136E51A";
    for (size_t n = 0; n < strlen(good); n++) {
        memcpy(tmp, good, n);
        tmp[n] = '\0';
        assert(pdu_decode(tmp, &p) == -1);
    }
    assert(pdu_decode("ZZ", &p) == -1 && pdu_decode(NULL, &p) == -1);
    assert(pdu_decode("0002", &p) == -1);   /* a SUBMIT, not a DELIVER */
    srand(1);
    for (int i = 0; i < 200000; i++) {
        int n = rand() % 420;
        for (int k = 0; k < n; k++) tmp[k] = "0123456789ABCDEF"[rand() % 16];
        tmp[n] = '\0';
        if (i % 2) memcpy(tmp, "0004", n >= 4 ? 4 : 0);   /* half of them look like a DELIVER */
        pdu_decode(tmp, &p);
    }
    puts("PASS: SMS PDUs decode, encode, split and survive bad input");
    return 0;
}
