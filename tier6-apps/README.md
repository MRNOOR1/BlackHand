# Tier 6 — Apps

**Purpose:** notes, music and voice memos. Sound is the earphones' (tier 5): the
carrier has no speaker or microphone for the CM4.

**Builds on:** Tier 3 (storage keeps the notes), Tier 4 (the screens are in the UI)
and Tier 5 (the earphones, through bluez-alsa).
**Needed by:** Tier 7 (the phone uses the audio daemon's volume).

## What's here
| Item | Role |
|---|---|
| `blackhand-audio/` | daemon on `/run/bh-audio.sock`: plays to the earphones (`plug:bluealsa`, the last connected) and records from their microphone (`bluealsa:PROFILE=sco`); volume |
| `ui/` | the NOTES screen, compiled into the tier 4 UI when tier 6 is in the build (`apps.h`) |
| `services.conf` | starts audio |

## Notes
Storage keeps them (`notes.*`, see tier 3), at most 100 of 2,000 bytes each.

| Where | Key | Does |
|---|---|---|
| List | W/S | move; NEW NOTE is first, then the notes, last edited first |
| List | A or E | open (a new note on NEW NOTE) |
| List | D | DELETE NOTE?, [A] yes |
| List | Q | home |
| Editor | digits, `*` | multitap text, typed at the end |
| Editor | A | new line |
| Editor | D | backspace |
| Editor | E or `#` | upper/lower case |
| Editor | Q | save and back; a note left empty is deleted. If storage can't save, it says NOT SAVED and stays open |

## Tests
### Host: `make test TIER=6`
- `test_wav_file.c`: a short recording write stops with a playable WAV prefix.
- Notes storage is tested with storage (`make test TIER=3`).

### By hand on the board
- Notes: write one with a second line, Q, it is first in the list with today's
  time; reopen it, it is all there; reboot, still there; delete it.
