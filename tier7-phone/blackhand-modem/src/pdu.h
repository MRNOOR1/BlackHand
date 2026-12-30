/*
 * pdu.h: SMS in PDU mode (3GPP 23.040 / 23.038), text as UTF-8.
 * Received: SMS-DELIVER, GSM 7-bit, 8-bit or UCS-2, one part of a long
 * message or a whole one. Sent: SMS-SUBMIT, GSM 7-bit when every character
 * has a GSM code, else UCS-2, split into parts with a concatenation header.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define SMS_PARTS_MAX   10    /* longest message sent: 1530 GSM or 670 UCS-2 characters */
#define PDU_HEX_MAX     360   /* one SUBMIT as hex: 1 + 175 octets, doubled */
#define SMS_PART_TEXT   720   /* one part's text as UTF-8, with room to spare */

typedef struct {
    char sender[48];          /* "+4917..." or "0171...", or a name ("Vodafone") */
    int alpha;                /* 1: sender is a name, not a number */
    long ts;                  /* when the network took it (SCTS), epoch seconds */
    int ref, total, seq;      /* long message: its reference and this part's place; total 1 if whole */
    char text[SMS_PART_TEXT];
} sms_part;

/* Decode one SMS-DELIVER given as hex (what AT+CMGL/AT+CMGR print). 0, or -1
 * if it is malformed or not a DELIVER (status reports are not used). */
int pdu_decode(const char *hex, sms_part *out);

/* Encode `text` to `number` as SMS-SUBMIT parts. Each part is hex starting
 * with the SMSC octet "00" (the SIM's centre); tpdu_len[i] is what AT+CMGS
 * takes. `ref` tags the parts of one long message. Returns the number of
 * parts, or -1 if the number is not digits (an optional leading '+') or
 * the text needs more than SMS_PARTS_MAX parts. */
int pdu_encode(const char *number, const char *text, uint8_t ref,
               char hex[SMS_PARTS_MAX][PDU_HEX_MAX], int tpdu_len[SMS_PARTS_MAX]);
