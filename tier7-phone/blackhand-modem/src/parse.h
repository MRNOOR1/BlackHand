/*
 * parse.h: the modem's reply lines (3GPP 27.007 / 27.005), as plain functions.
 */
#pragma once

#include <stddef.h>

/* A final result code: 1 OK, -1 an error (ERROR, +CME ERROR, +CMS ERROR),
 * 0 not final. */
int at_final(const char *line);

/* "+CLCC: 1,1,4,0,0,"+4917...",145": the call's id, direction (0 out, 1 in),
 * state (0 active, 1 held, 2 dialing, 3 alerting, 4 incoming, 5 waiting),
 * mode (0 voice) and number. 0, or -1 if it is not one. */
int parse_clcc(const char *line, int *id, int *dir, int *state, int *mode,
               char *number, size_t size);

/* "+CSQ: 21,99" -> signal bars 0-4 (0 also when unknown, rssi 99). */
int parse_csq_bars(const char *line);

/* "+CREG: 0,5" (or +CEREG/+CGREG): 1 home, 2 roaming, 0 not registered. */
int parse_creg(const char *line);

/* "+CPIN: READY" -> "ready", "pin", "puk", or "locked" for anything else. */
const char *parse_cpin(const char *line);

/* "+COPS: 0,0,"Vodafone.de",7" -> the operator's name, or "" if none. */
void parse_cops(const char *line, char *out, size_t size);

/* "+CMGL: 3,1,,24" -> the message's index, or -1. */
int parse_cmgl_index(const char *line);

/* "+CMTI: "ME",3" -> 1 if it announces a new message. */
int is_cmti(const char *line);

/* "+CGPSINFO: 3748.000000,S,14457.000000,E,090926,120000.0,10.2,2.0,0" (degrees
 * and minutes; metres; knots) as degrees, metres and km/h. 0, or -1 if it has
 * no position (all fields are empty until there is one). */
typedef struct { double lat, lon, altitude, speed; } gps_fix;
int parse_gps(const char *line, gps_fix *fix);

/* The outcome kept in history for a call that ended. */
const char *call_outcome(int incoming, int was_active, int hung_up_by_us, const char *last_result);
