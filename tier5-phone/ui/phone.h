/* The phone apps (calls, SMS, contacts), compiled into the tier 4 UI only when
 * tier 5 is in the build (BLACKHAND_PHONE). main.c and the settings screen call
 * the phone_* hooks below; the phone screens call each other directly. */
#ifndef BLACKHAND_PHONE_H
#define BLACKHAND_PHONE_H

#include <notcurses/notcurses.h>
#include <stdint.h>
#include "ui.h"

void phone_init(void);
void phone_shutdown(void);
/* Modem polling, an incoming call taking the screen, SMS arrival, call-time
 * audio and the history refresh. Returns 1 when the screen must be redrawn. */
int  phone_tick(screen_id *current, long now_ms);
/* Called after input moved the UI from `prev` to `current`. */
void phone_screen_changed(screen_id prev, screen_id current);
int  phone_draw(screen_id current, struct ncplane *screen);    /* 1 if drawn */
screen_id phone_input(screen_id current, uint32_t key);
int  phone_call_live(void);
int  phone_flush(void);          /* saves the SMS draft; 0 on success */
int  phone_storage_error(void);  /* the modem could not save history */
/* Factory wipe of contacts, history and the draft. Returns 0 when all of it
 * went; sets *corrupt_found when a corrupt contacts file was removed. */
int  phone_wipe(int *corrupt_found);

/* ── between the phone screens ─────────────────────────────────────────── */
void screen_calls_draw(struct ncplane *phone);
screen_id screen_calls_input(uint32_t key);
/* Start an outgoing call from anywhere; dials immediately and switches state. */
void screen_calls_start_outgoing(const char *name, const char *phone);
/* Switch to incoming-call UI; resolves caller name from contacts if possible. */
void screen_calls_set_incoming(const char *phone);
/* Drives DIALING→ACTIVE transitions and detects remote hangup without
 * requiring the user to press a key. */
void screen_calls_tick(void);
int screen_calls_is_dial_mode(void);
int screen_calls_is_live(void);

void screen_messages_draw(struct ncplane *phone);
screen_id screen_messages_input(uint32_t key);
/* Open the compose view with phone pre-filled; cursor lands in body field. */
void screen_messages_start_compose(const char *phone);
int screen_messages_is_compose_mode(void);
int screen_messages_flush(void);
int screen_messages_reset_draft(void);

void screen_contacts_draw(struct ncplane *phone);
screen_id screen_contacts_input(uint32_t key);
int screen_contacts_is_edit_mode(void);

#endif
