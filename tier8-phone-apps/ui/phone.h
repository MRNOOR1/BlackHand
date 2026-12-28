/* What the PHONE, MESSAGES and CONTACTS screens share: the modem's status,
 * asked at most once a second, and the contacts. */
#ifndef BH_PHONE_H
#define BH_PHONE_H

#include <stddef.h>
#include <stdint.h>

#include "ui.h"

#define NUMBER_MAX   20
#define CONTACTS_MAX 200

typedef struct {
    int reachable, present, registered, bars;
    char sim[12], op[24];
    char state[12], number[32];   /* the call: "idle", "incoming", "active", ... */
    int incoming, seconds, muted, speaker;
    int sms_queued;
    char sms_error[96];
    int calls;                    /* calls seen starting: a new value is a new call */
    int ended_secs;               /* the call that just ended */
    int64_t ended_until;          /* "CALL ENDED" shows until then */
} phone_status_t;

/* The status, asked again when a second old, or now. */
const phone_status_t *phone_status(void);
void phone_status_now(void);
int phone_in_call(void);
/* What stops a call or an SMS, or NULL. A SIM asking for its PIN isn't: the
 * PHONE screen asks for it. */
const char *phone_problem(void);

typedef struct { char name[32], number[24]; } phone_contact_t;
extern phone_contact_t phone_contacts[CONTACTS_MAX];
extern int phone_contacts_n;
/* From storage, sorted by name. -1 if storage didn't answer. */
int phone_contacts_load(void);
/* The contact's name, or NULL. Numbers match on their last 9 digits, so
 * "+61412345678" is "0412345678". */
const char *phone_name_of(const char *number);
int phone_same_number(const char *a, const char *b);

/* "14:02" today, else "12 DEC". */
void phone_when(char *out, size_t size, double ts);

/* The screens open each other here. */
screen_id messages_open(const char *number);   /* the conversation with number */
screen_id contacts_open_new(const char *number);   /* a new contact with number filled in */

#endif
