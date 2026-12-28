# Tier 3 — Plumbing

**Purpose:** the IPC library every daemon and the UI talk through, and the storage
daemon, the only writer of `/data`.

**Builds on:** Tier 1 (the service manager starts storage).
**Needed by:** Tier 4 (the UI's contacts, settings, PIN and draft), Tier 6 (notes) and Tier 7 (the
modem writes call and SMS history).

## What's here
| Item | Role |
|---|---|
| `blackhand-ipc/` | `libblackhand-ipc.a`: length-prefixed JSON over Unix sockets, `ipc_reply`, `ipc_call`, cJSON, E.164 numbers. Linked into every daemon; on the device only `bh-ipc` is installed |
| `bh-ipc` | `bh-ipc storage contacts.list`: one request from the shell, for testing without the UI. `-` reads the JSON from stdin, for use over ssh |
| `blackhand-storage/` | the storage daemon on `/run/bh-storage.sock` (runs as `bh-storage`) |
| `services.conf` | starts storage as `user = bh-storage` |
| `overlay/etc/init.d/S20-storage` | sets `0700` `bh-storage` ownership on `/data` and `1775` `bh-ipc` on `/run` |

## Data layout
```
/data/content/contacts/contacts.json      [{name, number}]
/data/content/numbers/<E.164>/sms.json    that number's SMS
/data/content/numbers/<E.164>/calls.json  that number's calls
/data/content/numbers/@<hex>/sms.json     SMS from a name ("Vodafone"), the name in hex
/data/content/draft.json                  the one unsent SMS
/data/content/notes.json                  [{id, ts, text}], last edited first
/data/settings/<group>.json               appearance, sound, security, connectivity, phone
```
- History is keyed by number, never by contact. A contact only puts a name on a
  number, so saving, renaming or deleting one never touches history.
- Numbers are normalised to E.164 in one place, storage, with the home country
  (`connectivity.country_iso`), so `0412 345 678` and `+61412345678` are one
  history and one contact. Without a home country, national numbers are kept as
  written.

The full method list is at the top of `storage_service.c`.

## Contracts
- **IPC:** one message is at most 32 KB. Every client socket enforces a 20 s
  `CLOCK_MONOTONIC` deadline across `send_msg`/`recv_msg` (overridable via
  `SO_SNDTIMEO`/`SO_RCVTIMEO`); daemons serve one request per accepted connection
  with bounded work. Sockets are created with `SOCK_CLOEXEC` and owned by group
  `bh-ipc` (`0660` when present, `0600` otherwise). A broken frame closes the
  stream. `ipc_call` is safe to call from several threads at once. The UI sets
  `ipc_wait_ms`, so it waits 4 s, and 0.2 s for a service that was late last time.
- **Storage:** `blackhand-storage` is the single schema-aware JSON daemon for
  `/data/content` and `/data/settings` (never SQLite), running unprivileged as
  `bh-storage` (`user = bh-storage` in `services.conf`, `PR_SET_NO_NEW_PRIVS`).
  `storage.wipe` and `settings.set` on the `security` group verify `SO_PEERCRED`
  (allowing `uid == 0` / same-UID host tests and denying other non-root peers
  with `"permission denied"`).
  Every write is atomic (tmp with `O_NOFOLLOW`, fsync, rename, fsync dir).
  `/data`, `/data/content`, `/data/settings`, and `/data/media` directories are
  owner-only (`0700`), and JSON files under `content/` and `settings/` are
  `0600` (media files under `/data/media`, e.g. `scp *.mp3` uploads, are exempt
  from `0600`). A file that exists, is 0 bytes, oversized (> 512 KB), or doesn't
  parse is an error (`"file unreadable"`), never "empty", and is never
  overwritten. Each number keeps its newest 60 SMS and 200 calls (up to 1000
  distinct number directories), and history, `calls_recent`, and the thread list
  drop their oldest entries until they fit one reply (`<= 31 KB`). Pre-`country_iso`
  national threads/calls/contacts fall back cleanly on read/mark/delete. 256 KB
  is held back in `.reserve` so history can still be written when `/data` is
  full. `storage.wipe` erases everything, corrupt files included, plus
  `/data/media` (tier 6's music and voice memos, recreating `/data/media/{music,memos}`
  at `0700` when `/data/media` was present).

## Tests
### Host: `make test TIER=3`
- `test_blackhand.c`: cJSON, country codes and E.164 (47 checks).
- `test_ipc_failure.c`: an incomplete frame invalidates the connection.
- `test_ipc_transport.c`, over real sockets with a 1 s timeout: round trip, empty
  and boundary sizes, a peer that sends in chunks, EINTR, a peer that hangs up
  mid-message, send, connect and request timeouts, an oversized reply, and
  `ipc_call`/`ipc_reply` from two threads at once, an error reply and no server.
- `storage.sh`: the real daemon, driven by the real `bh-ipc` (JSON as an argument
  and on stdin):
  - contacts: save, rename and renumber, one contact per number
  - SMS in and out, calls, a bad number refused
  - the draft: saved, kept, cleared
  - notes: new and edited, last edited first, first line as the title, too
    long or empty refused, deleted
  - settings by group; an unknown group refused
  - `/data` and every file owner-only, starting from a 0755 `/data` as in the image
  - everything survives a restart: contacts, unread count, mark read, recent calls
  - E.164: a national number is filed under `+61...` and found in either form
  - 40 SMS of 1000 characters still list; 400 threads still list, newest first
  - a corrupt file is an error and is never overwritten
  - a wipe removes everything, `/data/media` too

### Device: `make device-test TIER=3 HOST=<ip>`
Runs tiers 1 and 2 first, then:
| Check | Pass |
|---|---|
| blackhand-storage running | `pidof blackhand-storage` |
| storage answers | `bh-ipc storage ping` replies `pong` |
| /data is private to root | nothing under `/data` has group or other bits |
| a setting round-trips | `connectivity.device_test` set, then read back |
| storage restarted after kill | a new PID within 5 s |
| setting survived the restart | still read back |

The round trip leaves a `device_test` key in `connectivity.json`; nothing else is
touched.

### By hand
| Check | How | Pass |
|---|---|---|
| Contacts survive a reboot | `echo '{"name":"Test","number":"+61400000000"}' \| ssh root@<ip> bh-ipc storage contacts.save -`, then `ssh root@<ip> reboot`, then `ssh root@<ip> bh-ipc storage contacts.list` | `Test` is still listed |

JSON goes in on stdin (`-`): ssh hands a command line to the device's shell,
which would strip its quotes.

Passed on the device 2026-11-28 with the image from `48972f1`: 13/13, 6/6 and
6/6, and a contact saved at 11:25:12 was still listed after a reboot at 11:27:06.
Again with `f58d4fa` (`bh-ipc -`, the clock check's wait): 13/13, 6/6 and 6/6 run
35 s after boot, and a contact saved through `bh-ipc -` at 12:55:38 was still
listed after a reboot at 12:55:46.

## Known issues
- Storage serves one client at a time; each request is small and bounded.
- A contact has one number, and the whole contact list is one reply: about 400
  contacts fit.
- The wipe is a logical delete, not a secure erase.
- `ipc_dispatch.h` is still installed for the tier 7 daemons; it goes with tier 7.
