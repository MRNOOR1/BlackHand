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
| `ui/` | the NOTES, MUSIC and MEMOS screens (`audio.c`: what the last two share); `module.cmake` compiles them into the tier 4 UI, where they register on the home menu |
| `linux.fragment` | `uinput` built in: bluetoothd makes the earphones' buttons an input device with it |
| `services.conf` | starts audio |

## blackhand-audio
It owns `/data/media`: `music/` (copied in by `scp`) and `memos/`. Names
given to it are file names only: a path is refused.

| Method | Does |
|---|---|
| `music.list {folder?}` | the folders in `music/` (as `name/`), then its `.mp3` and 16-bit `.wav` files, sorted by name (at most 150, names up to 120 bytes); with `folder`, that folder's files. One level: folders in a folder aren't listed |
| `music.play {name, folder?}` | plays it, then the ones after it in that folder; a file that can't be played is skipped |
| `memo.list` | `[{name, secs}]` in `memos/`, newest first (at most 100) |
| `memo.record` | stops playing, records a new memo from the earphones' microphone, named by its start time (`2026-12-12_14-05-33.wav`; the next free second if there is one already); returns `{name}` |
| `record_stop` | stops it; the WAV is finished then. A memo cut off by power loss still plays, to where it was cut |
| `memo.play {name}`, `memo.delete {name}` | as named; not while recording |
| `play_pause`, `play_resume`, `play_stop` | as named |
| `play_next`, `play_previous` | the track after or before, in its folder. Before the first is the first again; after the last, playing ends |
| `volume {volume}` | 0-100, on the samples (the earphones' own volume works on top); kept in storage (`sound.media_volume`) 2 s after the last change |
| `status` | `playing`, `paused`, `recording`, `elapsed_ms`, `length_ms` (0: not known), `record_ms`, `level` (the loudest recorded since last asked, 0-100), `volume`, `dir` ("music", "memos" or ""), `folder` (in music, or ""), `name`, and `error`: why playing last stopped early ("NO EARPHONES", "CAN'T PLAY") |

Copy music in (`-O`: the board has no SFTP server; the `chown` lets the
factory wipe empty the folders, which boot also does):
`scp -O -r Rocky *.mp3 root@<board>:/data/media/music/ && ssh root@<board> chown -R bh-storage:bh-storage /data/media/music`

Buttons, read by the daemon from `/dev/input` (nothing grabs them):
- the carrier's VOL+ and VOL−: volume up and down by 10;
- the earphones' play/pause, next and previous (AVRCP, through `uinput`).

## Music
The list is the folders (`NAME/`) then the files in `/data/media/music`, read
when the screen or a folder opens; the title is the folder open, with how many
there are. What plays is marked `►` (`||` paused), with its name, time and
length below the list, or why playing stopped (NO EARPHONES, CAN'T PLAY).

NOW PLAYING shows the track, which one of its folder it is, the time, the length
and the volume. An MP3's length is an estimate unless its header has it.

| Key | In the list | NOW PLAYING |
|---|---|---|
| W/S | move | the track before or after, in its folder |
| A | open the folder, or play the track, then the ones after it in its folder | pause, resume |
| E | go to what is playing; with nothing playing, as A | pause, resume |
| D | stop | stop |
| Q | up out of a folder, then home; the music goes on | the list |

## Memos
Recorded from the earphones' microphone (HFP, 8 kHz, tier 5), listed newest
first with their date and length. While one records, its time and the last
seconds of sound show: a flat line means the microphone hears nothing.

| Key | Does |
|---|---|
| E | record; E or A stops. NO MICROPHONE if the earphones' microphone isn't there; RECORDING CUT SHORT if it goes silent for 2 s (the earphones dropped it), keeping what came before |
| W/S | move |
| A | play the selected memo; on the one playing, pause or resume |
| D | DELETE MEMO?, [A] yes |
| Q | home; a recording stops and is kept |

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
- `ui.sh`: MUSIC and MEMOS in the real UI (a 30×17 tmux window), on the real
  audio and storage daemons. `fake_earphones.c` stands in for the earphones:
  ALSA's null device, taking as long as real ones would. Folders, an MP3's
  length, pause, the tracks before and after, the end of a folder, the volume,
  stop, no earphones; a memo recorded, played, deleted, and kept on Q.
- Notes storage is tested with storage (`make test TIER=3`).

### On the board: `make device-test TIER=6 HOST=<ip>`
The audio daemon and `uinput` are there, the media folders are owner-only, a
track copied in is listed, a path is refused, play answers (or says no
earphones), volume is set, and a note goes through storage and back.

### By hand on the board
- Buttons: VOL+ and VOL− change `volume` in `bh-ipc audio status`; the
  earphones' play/pause, next and previous work while music plays.
- Music: copy two MP3s in, connect earphones, open MUSIC, play the first; the
  second follows; pause, resume, next, back, stop; the length is right; with no
  earphones it says NO EARPHONES.
- Memos: earphones on, E, speak (the wave moves with your voice), E; the memo is first, with its length; A plays
  it back; D, A deletes it.
- Notes: write one with a second line, Q, it is first in the list with today's
  time; reopen it, it is all there; reboot, still there; delete it.
