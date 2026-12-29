# Tier 7 — Phone

**Purpose:** calls, SMS and GPS over the SIM7600G-H modem. Call audio is the carrier's
own: the modem drives the NAU8810 codec (earpiece, loudspeaker, microphone).

**Builds on:** Tier 3 (storage keeps call and SMS history).
**Needed by:** Tier 8 (the screens) and Tier 9 (the GPS screen).

## What's here
| Item | Role |
|---|---|
| `blackhand-modem/` | daemon on `/run/bh-modem.sock`: the modem's serial line, SIM, network, calls, SMS, GPS |
| `services.conf` | starts the modem daemon |

## Hardware: the swapped serial lines
On the carrier as made, UART2's lines are crossed the wrong way. Read from the
layout's own pad list, and measured: the modem's output arrives on GPIO0.

| CM4 pin | GPIO | UART2 | U11 (TXS0102) | Modem pin | Modem side |
|---|---|---|---|---|---|
| 35 | GPIO1 | receives | pad 8, B1 ↔ A1 | 68, RXD | receives |
| 36 | GPIO0 | transmits | pad 1, B2 ↔ A2 | 71, TXD | transmits |

So UART2 stays off and the daemon runs a software serial instead (`at.c`): it
reads GPIO0 from the kernel's timestamped edge events and sends on GPIO1 bit by
bit. It's good for 9600 baud, so on first contact the daemon moves the modem
from its factory 115200 to 9600 for good (`AT+IPREX=9600`). U11 shifts levels
both ways by itself, so the crossing is the only problem.

A later carrier fixes this by crossing pads 1 and 8 of U11 (or the traces to
CN1 pins 35 and 36); then `dtoverlay=uart2` brings back the hardware UART, and
the daemon finds `/dev/ttyAMA2` before it tries the software serial.

The rest of the modem's wiring is right: power key GPIO18, reset GPIO23 and
flight mode GPIO24, each through an N-FET (high = pressed); 4.2 V always on;
1.8 V on U11's modem side, 3.3 V on the CM4's, always enabled. RI, DTR, RTS and
CTS aren't wired, so there is no flow control and no wake line.

## blackhand-modem
One thread. It finds the port that answers `AT` (`/dev/ttyAMA1`-`4`, then the
software serial, `gpio`; `ttyAMA0` is Bluetooth's; `BH_MODEM_PORT` names another), pressing the power key
for 0.6 s if none does (at most once in five minutes; 2.5 s would turn it off),
then sets it up: errors in words, caller ID, SMS as PDUs kept in the modem's
memory (`+CMTI`), audio on the loudspeaker while idle (calls start on the
earpiece). An incoming call rings every 3 s and a new SMS beeps, both from the
modem itself: `AT+CLDTMF` tones, or `AT+CTTS` speech, whichever the modem has
(the log says which). How loud, or not at all, is Settings > Sound (`ringer`,
`silent`), read before each ring; a call has its own volume. A modem that stops answering three commands is
looked for again; one that restarts by itself (`RDY`) is set up again.

| Method | Does |
|---|---|
| `status` | `present`, `port`, `error`, `sim` (ready, pin, puk, locked, absent), `registered`, `roaming`, `operator`, `signal` (0-4), `call` {`state` (idle, dialing, alerting, incoming, active, held, waiting), `number`, `incoming`, `seconds`, `muted`, `speaker`}, `gps` {`on`, `seconds` (since it was turned on), and once it has had a position `age` (seconds), `lat`, `lon` (degrees), `altitude` (m), `speed` (km/h)}, `sms_queued`, `sms_error`, `sms_unsaved`, `storage_error` |
| `sim.unlock {pin}` | enters the PIN, then sets the modem up again |
| `call.dial {number}` | digits, `*`, `#`, an optional leading `+` |
| `call.answer`, `call.hangup` | hang up also rejects a ringing call |
| `call.dtmf {digits}` | tones during a call (`0-9*#A-D`) |
| `call.mute {on}`, `call.speaker {on}` | speaker: the loudspeaker (`AT+CSDVC=3`) instead of the earpiece (`=1`); both reset when the call ends |
| `call.volume {level}` | 0-5 (`AT+CLVL`), for calls until the daemon restarts; ringing sets its own |
| `sms.send {number, body}` | queued (up to 8); sent when no call is on; `sms_error` says if it failed after three tries |
| `gps {on}` | the modem's satellite receiver (`AT+CGPS`) on or off |
| `at {cmd}` | one raw AT command and its lines; root only. For bring-up by hand |

While a modem command runs, `status` is still answered and one other request
waits for the command to end; it gets `busy` only after ~3 s, and so does any
request after it.

**Calls** are followed by polling `AT+CLCC` once a second while one exists, and whenever a
`RING`, `+CLIP` or `NO CARRIER` hints at one. When it ends it goes to history:
`answered` (with its length), `missed`, `rejected`, `cancelled`, `busy`,
`no_answer` or `failed`. One call at a time: a second (waiting) call is not
handled.

**SMS in:** read with `AT+CMGL=4` at start, on every `+CMTI` and every ten
minutes. The parts of a long message are joined (a day after the first part,
whatever came is kept, `[...]` for the rest). A message is deleted from the modem
only after storage says it has it, so nothing is lost to a crash or a full disk.
One it can't read (a status report, or damaged) is deleted only when a second
look half a minute later can't read it either: a character lost on the line
looks the same.
GSM 7-bit (with the extension table), 8-bit and UCS-2 (emoji too).

**SMS out:** GSM 7-bit when every character has a GSM code, else UCS-2; 160/70
characters in one SMS, 153/67 a part after that, at most 10 parts; a character
is never split between parts. Kept in history once every part is sent.

**GPS** works without a SIM. While it is on the position is read every 2 s
(`AT+CGPSINFO`), but not during a call. It is off whenever the daemon starts, on
again after the modem restarts by itself, and the position is only ever in
memory: never stored, logged or sent. The antenna goes on CN4, which always has
3.3 V for an active one.

## Tests
### Host: `make test TIER=7`
- `test_pdu.c`: a published PDU and ones made by a separate (Python) encoder
  decode; encoding matches the classic `hellohello`; long messages split at
  every boundary and come back whole; every cut-short PDU and 200,000 random
  ones are refused without reading past the end (under AddressSanitizer).
- `test_parse.c`: `+CLCC`, `+CSQ`, `+CREG`/`+CEREG`, `+CPIN`, `+COPS`, `+CMGL`,
  final result codes, each call outcome, and `+CGPSINFO` (hemispheres, no
  position yet, damaged or impossible ones).
- `test_modem_storage.c`: storage failures are told apart from success.
- `test_softserial.c`: edges as the kernel reports them, each off by up to
  15 µs, read back into every byte value; a broken stop bit loses that
  character only; a character still arriving isn't given out early.
- The daemon itself, with a fake modem, is driven by Tier 8's and Tier 9's UI tests.

### On the board: `make device-test TIER=7 HOST=<ip>`
UART2 is off, the daemon answers, the modem answers `AT` on the software serial
at 9600 baud and is a SIM7600, the
SIM is ready, it registers, there is signal, its SMS memory reads in PDU mode,
and bad numbers and a hang-up with no call are refused.

### By hand on the board
The screens are Tier 8's (its README). Without them:

With `bh-ipc` (watch `bh-ipc modem status` on the board while doing each):
- Call out: `echo '{"number":"<your phone>"}' | bh-ipc modem call.dial -`; it
  rings, answer it; you hear each other through the earpiece and microphone;
  `call.speaker {"on":true}` moves it to the loudspeaker; hang up; the call is in
  `bh-ipc storage history.calls_recent`.
- Call in: call the board; `status` shows `incoming` and your number;
  `call.answer`; talk; hang up from the phone. Again, unanswered: kept as `missed`.
- SMS in: send the board a short one, then a long one with an emoji; both are in
  `history.sms_threads` whole, and `AT+CMGL=4` (through `at`) is empty after.
- SMS out: `echo '{"number":"<your phone>","body":"hi €"}' | bh-ipc modem sms.send -`,
  then a long one; your phone gets both, the long one as one message.
- The ring: the log says `ring with AT+CLDTMF` (or `AT+CTTS`, or `nothing`);
  call the board and hear it from the loudspeaker every 3 s; a new SMS beeps.

## Not done yet
- The ring is the modem's own tone or speech, if it has either: which one the
  SIM7600G-H has is untried. A ringtone file would need the earphones.
- A second (waiting) call, conference calls, USSD (`*100#`), MMS, mobile data.
