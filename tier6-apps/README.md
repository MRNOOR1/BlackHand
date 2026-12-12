# Tier 6 — Apps

**Purpose:** notes, music and voice memos. Sound is the earphones' (tier 5): the
carrier has no speaker or microphone for the CM4.

**Builds on:** Tier 3 (storage keeps the notes), Tier 4 (the screens are in the UI)
and Tier 5 (the earphones, through bluez-alsa).
**Needed by:** Tier 7 (the phone uses the audio daemon's volume).

## What's here
| Item | Role |
|---|---|
| `blackhand-audio/` | daemon on `/run/bh-audio.sock`: plays and records, volume. Moved here unchanged from the phone tier, not reworked yet |
| `services.conf` | starts audio |

## Tests
### Host: `make test TIER=6`
- `test_wav_file.c`: a short recording write stops with a playable WAV prefix.
