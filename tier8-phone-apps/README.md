# Tier 8 — Phone apps

**Purpose:** the PHONE, MESSAGES and CONTACTS screens, first on the home menu.
They talk to the modem daemon for calls and SMS, and to storage for history,
contacts and the draft.

**Builds on:** Tier 7 (the modem daemon), Tier 4 (the UI they are built into)
and Tier 3 (storage).
**Needed by:** nothing.

## What's here
| Item | Role |
|---|---|
| `ui/phone.c`, `phone.h` | what the screens share: the modem's status (asked at most once a second), the contacts, and the status strip's signal bars |
| `ui/screen_phone.c` | PHONE |
| `ui/screen_messages.c` | MESSAGES |
| `ui/screen_contacts.c` | CONTACTS |
| `ui/module.cmake` | adds them to the tier 4 UI |
| `Config.in`, `buildroot.fragment` | `BR2_PACKAGE_BLACKHAND_PHONE_APPS`: the UI builds these in (no package of its own) |

## PHONE
The header shows the operator and signal (`|||.`), or what stops a call: NO
MODEM, NO SIM, SIM LOCKED, STARTING, NO SERVICE. Home and the lock screen show "2 MISSED" until
PHONE is opened (when is kept in storage: `phone.calls_seen`).

| When | Keys |
|---|---|
| Idle | digits `*` `#` (`+` first) type a number, D deletes one, A calls it; with nothing typed W/S pick a recent call (missed ones red): A calls back, D deletes it (asks first). E saves the number as a contact, or messages it if it is one. Q home |
| The SIM asks for its PIN | digits, then A |
| A call rings | the screen comes to the front from anywhere, the lock screen too: A answers, D rejects |
| In a call | D hangs up, Q mutes, E speaker or earpiece, W/S volume (0-5), digits send tones. The phone doesn't lock |
| After | CALL ENDED and its length for 3 s, then PHONE (or the lock screen, if it was locked) |

## MESSAGES
Home and the lock screen show the unread count ("3 NEW").

| Where | Keys |
|---|---|
| The list | NEW MESSAGE, then a conversation per number, newest first, with its unread count or time; the picked one's last message below. A opens, D deletes it (asks first), Q home |
| A conversation | theirs on the left, yours indented; opening marks it read; new ones show within 3 s. W/S scroll, A or E reply, D deletes it, Q back |
| NEW MESSAGE | digits type a number, or W/S pick a contact; A next |
| Typing | digits multitap (`2` `2` is b), `*` punctuation, E or `#` case, D deletes, A sends, Q back. Up to 459 characters (three SMS). What isn't sent is kept as the draft (storage keeps one) |

Sending shows SENDING... until the modem has sent it, then it's in the
conversation; NOT SENT if it gave up, and the text goes back to the draft.

## CONTACTS
| Where | Keys |
|---|---|
| The list | NEW CONTACT, then A to Z; the picked one's number below. A digit jumps to its letters: 5 to J, again to K, then L. A opens, Q home |
| A contact | W/S pick CALL, MESSAGE, EDIT or DELETE (asks first), A does it, Q back |
| New or edit | W/S switch NAME and NUMBER. Name: multitap, E or `#` case. Number: digits, `+` first. D deletes, A saves, Q cancels |

Names go on numbers: a number is matched by its last 9 digits, so
`0412 345 678` and `+61412345678` are one contact. Storage refuses a number it
can't read (NOT SAVED).

## Tests
### Host: `make test TIER=8`
`ui.sh` runs the real UI (a 30×17 tmux window), storage and modem daemon, with
`fake_modem.py` (a pseudo-terminal answering the AT commands for calls and SMS)
as the modem:
- PHONE: the status strip's signal; dial; a slow modem makes requests wait,
  not fail; speaker, mute, a tone, hang up; E on
  a new number opens NEW CONTACT with it; a call over the lock screen, answered
  and ended from the far end; one missed while locked, then "1 MISSED" on home
  until PHONE is opened; rejected; called back from RECENT; a recent call
  deleted; PHONE UNAVAILABLE and no signal when the daemon is gone.
- MESSAGES: an unreadable SMS is kept after one look and deleted after a
  second; an SMS arrives ("1 NEW" on home, unread in the list, its text);
  opened, it's read; a multitap reply goes out through the modem and is kept
  as sent; one the modem refuses shows NOT SENT and its text is the draft
  again; a new message to a typed number, left half-typed, is kept as the
  draft; a conversation deleted.
- An SMS from a name ("My Bank") is a conversation under that name, with no
  reply.
- CONTACTS: added (in order), found by a letter's digit, opened, renamed, deleted; MESSAGE and CALL from
  one.
- Settings > Sound: a low ringer rings at the lowest volume and a call has its
  own; SILENT is kept, and a call then comes up without ringing.

### On the board: `make device-test TIER=8 HOST=<ip>`
The UI has the three screens; storage keeps the `phone` settings.

### By hand on the board
Needs a SIM and Tier 7's checks passing.
- PHONE: type your phone's number, A; answer it; talk both ways; E to the
  loudspeaker and back; Q mutes; D hangs up. It's first in RECENT.
- Lock the phone, call the board: it rings and comes up over the lock screen
  with your number (your name, if you're a contact); A answers; hang up from
  your phone; back to the lock screen. Call again and don't answer: home says
  "1 MISSED"; RECENT shows it in red.
- MESSAGES: send the board an SMS: home says "1 NEW"; open it; reply; your
  phone gets the reply.
- Settings > Sound: RINGER LOW, call the board: quieter than HIGH; SILENT ON:
  the call comes up without a sound.
- CONTACTS: add yourself; the call and SMS show your name.

## Not done yet
- A second (waiting) call, and a list of all calls beyond the last 30.
- Importing contacts.
