/*
 * modem.h: the SIM7600's state and what can be asked of it. Everything
 * runs on the daemon's one thread; modem_tick does the periodic work.
 * The actions return NULL when done, or why not.
 */
#pragma once

#include "cJSON.h"

void modem_tick(void);                 /* bring-up, polling, the SMS outbox and inbox */
void modem_urc(const char *line, void *ctx);
cJSON *modem_status(void);

const char *modem_sim_unlock(const char *pin);
const char *modem_dial(const char *number);
const char *modem_answer(void);
const char *modem_hangup(void);
const char *modem_dtmf(const char *digits);
const char *modem_mute(int on);
const char *modem_speaker(int on);
const char *modem_volume(int level);
const char *modem_sms_send(const char *number, const char *body);
/* Off again whenever the daemon starts. */
const char *modem_gps(int on);
/* A raw command, for bring-up by hand: its lines, or NULL with *why set. */
cJSON *modem_raw(const char *cmd, const char **why);
