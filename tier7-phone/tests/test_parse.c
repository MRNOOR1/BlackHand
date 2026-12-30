/* The modem's reply lines, and what a finished call is kept as. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "parse.h"

int main(void) {
    int id, dir, state, mode;
    char number[32], op[48];

    assert(at_final("OK") == 1 && at_final("ERROR") == -1);
    assert(at_final("+CME ERROR: SIM not inserted") == -1 && at_final("+CMS ERROR: 500") == -1);
    assert(at_final("RING") == 0 && at_final("OK ") == 0);

    assert(parse_clcc("+CLCC: 1,1,4,0,0,\"+4917612345678\",145", &id, &dir, &state, &mode, number, sizeof(number)) == 0);
    assert(id == 1 && dir == 1 && state == 4 && mode == 0 && !strcmp(number, "+4917612345678"));
    assert(parse_clcc("+CLCC: 2,0,0,0,0", &id, &dir, &state, &mode, number, sizeof(number)) == 0);
    assert(dir == 0 && state == 0 && number[0] == '\0');
    assert(parse_clcc("+CLCC: 1,0,2,0,0,\"1234567890123456789012345678901234567890\",129",
                      &id, &dir, &state, &mode, number, 8) == 0 && !strcmp(number, "1234567"));
    assert(parse_clcc("+CLCC: 1,1,9,0,0", &id, &dir, &state, &mode, number, sizeof(number)) == -1);
    assert(parse_clcc("+CLCC: x", &id, &dir, &state, &mode, number, sizeof(number)) == -1);
    assert(parse_clcc("RING", &id, &dir, &state, &mode, number, sizeof(number)) == -1);

    assert(parse_csq_bars("+CSQ: 25,99") == 4 && parse_csq_bars("+CSQ: 12,0") == 2);
    assert(parse_csq_bars("+CSQ: 99,99") == 0 && parse_csq_bars("+CSQ: 1,0") == 0 && parse_csq_bars("junk") == 0);

    assert(parse_creg("+CREG: 0,1") == 1 && parse_creg("+CREG: 0,5") == 2 && parse_creg("+CREG: 0,2") == 0);
    assert(parse_creg("+CEREG: 1") == 1 && parse_creg("+CEREG: 2,1,\"1A2B\",\"01A2B3C4\",7") == 1);
    assert(parse_creg("+CREG") == 0);

    assert(!strcmp(parse_cpin("+CPIN: READY"), "ready") && !strcmp(parse_cpin("+CPIN: SIM PIN"), "pin"));
    assert(!strcmp(parse_cpin("+CPIN: SIM PUK"), "puk") && !strcmp(parse_cpin("+CPIN: PH-SIM PIN"), "locked"));

    parse_cops("+COPS: 0,0,\"Vodafone.de\",7", op, sizeof(op));
    assert(!strcmp(op, "Vodafone.de"));
    parse_cops("+COPS: 0", op, sizeof(op));
    assert(op[0] == '\0');

    assert(parse_cmgl_index("+CMGL: 3,1,,24") == 3 && parse_cmgl_index("+CMGL: x") == -1);
    assert(parse_cmgl_index("07911326") == -1);
    assert(is_cmti("+CMTI: \"ME\",3") && !is_cmti("+CMT: ,24"));

    gps_fix f;
    assert(parse_gps("+CGPSINFO:3748.000000,S,14457.000000,E,090926,120000.0,10.2,2.0,0", &f) == 0);
    assert(fabs(f.lat + 37.8) < 1e-6 && fabs(f.lon - 144.95) < 1e-6 && f.altitude == 10.2 && fabs(f.speed - 3.704) < 1e-6);
    assert(parse_gps("+CGPSINFO: 4042.767000,N,07400.360000,W,090926,120000.0,-3.0,0", &f) == 0);   /* no course */
    assert(fabs(f.lat - 40.712783) < 1e-6 && fabs(f.lon + 74.006) < 1e-6 && f.altitude == -3);
    assert(parse_gps("+CGPSINFO: ,,,,,,,,", &f) == -1 && parse_gps("+CGPSINFO: 0", &f) == -1 && parse_gps("OK", &f) == -1);
    assert(parse_gps("+CGPSINFO:9061,N,18100,E,090926,120000,0,0,0", &f) == -1);
    assert(parse_gps("+CGPSINFO:3760,N,14400,E,090926,120000,0,0,0", &f) == -1);
    assert(parse_gps("+CGPSINFO:nan,N,14400,E,090926,120000,0,0,0", &f) == -1);
    assert(parse_gps("+CGPSINFO:3748.0,X,14457.0,E,090926,120000,0,0,0", &f) == -1);

    assert(!strcmp(call_outcome(1, 1, 0, ""), "answered") && !strcmp(call_outcome(0, 1, 1, ""), "answered"));
    assert(!strcmp(call_outcome(1, 0, 0, ""), "missed") && !strcmp(call_outcome(1, 0, 1, ""), "rejected"));
    assert(!strcmp(call_outcome(0, 0, 1, ""), "cancelled") && !strcmp(call_outcome(0, 0, 0, "BUSY"), "busy"));
    assert(!strcmp(call_outcome(0, 0, 0, "NO ANSWER"), "no_answer") && !strcmp(call_outcome(0, 0, 0, "NO CARRIER"), "failed"));
    puts("PASS: modem replies and positions parse, call outcomes");
    return 0;
}
