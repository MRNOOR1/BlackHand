# Tier 4 — UI

**Purpose:** the notcurses UI: home, settings, the lock (hand white) and PIN, and
the keypad. Higher tiers plug screens in via `bh_register_screen()` and
`module.cmake`: Tier 5 registers Bluetooth under Settings > Connectivity (Wi-Fi is this tier's own); Tier 6
registers Notes, Music, and Memos on the home menu; Tier 8 registers PHONE,
MESSAGES and CONTACTS, and Tier 9 GPS. PHONE's `takes_over` brings a ringing call to the front
from any screen, the lock screen too; a screen's `badge` puts a note on its
home row and on the lock screen ("2 MISSED"). The status strip's signal is none (`hardware.c`, a weak
symbol) unless Tier 8 replaces it with the modem's.

**Builds on:** Tier 2 (run via `/etc/blackhand/session-cmd` inside the `bh` tmux
session) and Tier 3 (IPC, and storage keeps its settings and PIN).
**Needed by:** Tier 5 (`tier5-bluetooth/ui/`), Tier 6 (`tier6-apps/ui/`),
Tier 8 (`tier8-phone-apps/ui/`) and Tier 9 (`tier9-gps/ui/`).

## What's here
| Item | Role |
|---|---|
| `notcurses/` | notcurses 3.0.11 (`notcurses.hash` verified): no multimedia, no C++, no GPM |
| `config.txt`, `linux.fragment`, `overlay/etc/init.d/S40-battery` | the battery gauge: an INA219 at 0x40 on I2C1, named by hand because there is no udev. `hardware.c` reads the cell's voltage and current every 10 s. At 0 % (3.3 V at rest) for three readings, off the cable, the phone powers off |
| `overlay/etc/localtime` | a link to `/run/localtime`: the time zone picked in Settings > Region, for every program. The zones are Buildroot's tzdata (`buildroot.fragment`) |
| `overlay/etc/blackhand/session-cmd` | tier 2 `bh-session` drop-in (`exec /usr/bin/blackhand-ui`) |
| `blackhand-ui/src/` | the UI (CMake, `-Wall -Wextra`), 30×17 grid |
| `main.c`, `ui.c`, `ui.h` | event loop, key filter (`bh_should_dispatch_key`), and `bh_screen_t` screen registration table |
| `screens/` | home (dynamic `BH_MOUNT_HOME_MENU` + lock screen + PIN prompt) and settings (Appearance with Dark Mode + Timeout, Security, Sound, dynamic Connectivity, Wi-Fi under it, Region (country and time zone), System Info (the build, the IP address, the space left on `/data`, the battery), Restart, Power Off) |
| `services/` | independent `appearance`/`security`/`sound` settings, PIN + persisted `fail_count` lockout, theme, multitap text entry, Wi-Fi (`wifi_service.c`, wpa_supplicant's control socket), and the region (`region_service.c`) |
| `bh_skin.c`, `frame_renderer.c`, `draw_utils.c` | border, status strip, header/footer rules, UTF-8 `wcwidth()` clipping/sanitization (`bh_utf8_fit`, `bh_sanitize`), list rows, and popups |
| `ui-ipcs/storage_ipc.c` | the UI's calls to storage over `ipc_call()` |

`blackhand-ui.mk` passes enabled higher-tier UI directories in
`-DBLACKHAND_UI_MODULES=...`; `CMakeLists.txt` includes each module's
`module.cmake`, and modules register themselves with `bh_register_screen()` via
`__attribute__((constructor))`.

## Keys
W/S move, A accepts, D is the destructive action (reject, delete, backspace),
Q goes back, E opens or saves. Digits are text only: dial, multitap, PIN. On
home, digits open the menu items in order. Unlock: Q then E within 2 s, then
the PIN.

## Settings and the PIN
| What | Where (storage) |
|---|---|
| night mode, screen timeout (`15s`–`600s`, default `60s`) | `settings/appearance.json`: `night_mode`, `timeout_sec` |
| the lock (hand white) | `settings/security.json`: `hand_white` |
| silent, ringer (1 low to 3 high; tier 7 rings by them), media volume (set through tier 6's daemon, which keeps it) | `settings/sound.json`: `silent`, `ringer`, `media_volume` |
| the PIN & persisted failure counter | `settings/security.json`: `pin` = `bhpin2:<rounds>:<salt>:<hash>`, `fail_count` |

- The country and the time zone are `country_iso` and `timezone` in
  `settings/connectivity.json`. With no country, `0412…` and `+61412…` are two
  people to storage; with no time zone the clock is UTC. Picking a country picks
  its time zone, or asks which when it has several.
- Networks joined on the phone are in `settings/connectivity.json`:
  `"<name in hex>": "<key>"`, the key derived from the password, never the
  password itself. Whoever has the key can join that network, as with
  `wpa_supplicant.conf`. The UI gives them to wpa_supplicant each time it
  starts; the build's own network (`wifi.env`) is always there too.
- Wi-Fi OFF lasts until the phone restarts: SSH comes in over Wi-Fi.
- Settings are kept in memory (each group loaded on its own
  so corrupt `appearance.json` cannot block unlocking) and each change is
  written through. A failed write shows `SETTINGS NOT SAVED` above the footer rule.
- Storage and the UI are both services, and storage may answer later. Until
  `security.json` answers, **the phone counts as locked and no PIN is accepted**.
  Loading is retried once a second.
- The default PIN `0000` is written only when storage answers and has no PIN, so
  a slow storage can never replace a real PIN. A PIN value that doesn't parse is
  never overwritten and nothing unlocks against it.
- A check takes about 95 ms on the CM4 (600000 rounds took 2.8 s, with the UI
  waiting). Two wrong PINs are free, then each wrong guess adds 5 s lockout up
  to 60 s; `fail_count` persists in `security.json` so a reboot enforces the
  lockout window from boot.
- An older `bhpin1:` PIN (600000 rounds) still unlocks and is saved as `bhpin2`
  the first time it does.
- The factory wipe (Security > WHITE WIPE, after the PIN) stops active media via
  `on_pre_wipe()`, calls `storage.wipe`, runs `on_wipe()` on registered screens,
  truncates `/var/log/blackhand/*.log`, and writes defaults and `0000` back.
- The UI writes nothing in `/data` itself.

## Tests
### Host: `make test TIER=4`
- `test_ui_unit.c`:
  - multitap `'1'` immediate commit (`"11"`) and `'2'`–`'9'` digit cycling
  - `bh_should_dispatch_key()` `NCTYPE_PRESS`/`NCTYPE_RELEASE` 2-key rollover & `NCTYPE_REPEAT`
  - `bh_sanitize()` & `bh_utf8_fit()` (`Cc`/`Cf` stripping, `wcwidth()` wide chars, `max <= 0`)
  - `bh_register_screen()` deterministic ordering & mount filtering
  - `multitap_jump()` goes letter by letter through a sorted list
  - `battery_percent()` runs from 0 to 100 and never rises as the voltage falls
- `test_pin.c`, against the real storage daemon:
  - storage down: nothing unlocks, nothing written
  - storage up with no PIN: `0000` is written
  - a change: only its verifier is stored
  - the PIN survives a restart (a fresh process)
  - storage down at start: the real PIN is not replaced
  - an older `bhpin1` PIN unlocks and is upgraded to `bhpin2`
  - `fail_count` persists across restarts and enforces boot lockout
  - an unreadable PIN value unlocks nothing and is never overwritten
- `ui.sh`: the real UI, built from the sources `CMakeLists.txt` lists, in a
  30×17 tmux window on the real storage daemon:
  - no battery gauge: `?%`; a low cell: `BATTERY LOW 8%`, gone on the cable
  - RESTART and POWER OFF ask first
  - an empty cell powers the phone off, but not one dip, nor on the cable
  - one level just before and just after the cable comes out, and a `+` while it's in
  - storage down: the phone stays locked
  - storage up, first boot: unlocked home, `65%` right-aligned on row 1
  - dark mode on, saved in `appearance.json`, kept after a UI restart
  - dark mode applied when the UI starts before storage answers
  - `Q` exit-arm expires after 2 s, PIN prompt renders `----` and `[Cancel]`
  - wrong PIN refused; `0000` unlocks; only verifier stored
  - `TIMEOUT` cycles to `15s` and auto-locks after 15 s
  - corrupt `appearance.json` does not prevent unlocking with `0000`
  - Wi-Fi, against `fake_wpa.py`: the list, a password typed in multitap, a
    wrong one asks again, a joined network kept and given back after a restart,
    off and on, forget, an open network
  - region: a country with one time zone, one with several, the clock follows,
    and the time zone is set again at the next start
  - system info: the address and the free space
  - factory wipe clears content area, lists Notes/media/calls/SMS, confirms on `A`, resets storage to defaults
  - nothing in `/data` outside storage's folders

### Device: `make device-test TIER=4 HOST=<ip>`
Runs tiers 1–3 first, then:
| Check | Pass |
|---|---|
| blackhand-ui running | `pidof blackhand-ui` |
| it runs in the bh session's pane | its parent is the pane's process (the session's restart loop) |
| the screen is drawn | the pane shows `BLACKHAND` |
| the PIN is a verifier in storage | `security.pin` starts `bhpin2:` |
| the UI writes nothing past storage | `/data` has only `content` and `settings` |
| time zones to pick from | `/usr/share/zoneinfo/zone.tab`, and `/etc/localtime` links to `/run/localtime` |
| the battery gauge gives a cell's voltage | `in1_input` is 2500 to 4500 mV |
| and its current, through the board's 4 mOhm | `shunt_resistor` is 4000, `curr1_input` is -1500 to 3000 mA |
| a killed UI is restarted | a new PID within 5 s |

### By hand (on the panel)
| Check | How | Pass |
|---|---|---|
| UI at boot | power on | home (first boot) or the lock screen |
| Every key | W S A D Q E and the digits on home and in settings | each does what Keys above says |
| Lock screen | look at it | the time, the date, and with tier 8 missed calls and new messages |
| Lock and PIN | Settings > Security > HAND WHITE, then Q, E, `0000` | locks; a wrong PIN says WRONG PIN; `0000` unlocks |
| Auto-lock | leave it alone for 60 s | the lock screen |
| Settings kept | turn dark mode on, `ssh root@<ip> reboot` | still dark after the reboot |
| Region | Settings > REGION: pick yours, then `reboot` | the clock is right, and still right after the reboot |
| Wi-Fi | Settings > Connectivity > WI-FI: join a phone's hotspot (WPA2), then `reboot` | CONNECTED and an address; back on a known network after the reboot |
| Battery | a full cell, then the phone off the charger for an hour | 100%, with a `+` on the cable, then less; from 15 % it turns red and BATTERY LOW shows for 10 s; at 0 % the phone powers off by itself |
| Volume buttons | `ssh -t root@<ip> 'hexdump -C /dev/input/event0'`, press VOL+; then `event1` and VOL− (`-t`: through a pipe hexdump holds its output) | lines appear on each press and release (Ctrl-C to stop) |

Passed on the device 2026-11-29 at `e5ac60b`: 13/13, 6/6, 6/6 and 6/6, and by
hand: auto-lock, lock and unlock, a quick PIN (95 ms measured), dark mode. The
keys were driven over SSH (`bh-session`); the board's own keypad is still to try.

## Known issues
- The battery level is the cell's voltage, corrected for its current through a
  measured 0.13 Ohm. The curve is a typical lithium cell's, not this one's, and
  the level still drifts for minutes after the cable moves (20 to 9 % in 43 s, on
  a nearly empty cell).
- Screens ask the daemons while drawing. One that is stuck freezes the UI for
  4 s, once, then for 0.2 s each time it is asked until it answers.
- Wi-Fi joins WPA2 and open networks. WPA3-only, WEP, company (EAP) and hidden
  networks can't be joined.
- No brightness control. The dev panel's backlight is plain GPIO; on the carrier's
  FPC2 it is GPIO12, a PWM pin, so dimming is possible once the panel moves there.
- The 4-digit PIN is low entropy and doesn't encrypt `/data`.
- The volume buttons are kernel key events (`gpio-keys`, brought up in tier 1):
  the UI reads keys from tmux, so it doesn't see them. With tier 6 in the build
  the audio daemon reads them.
- The keypad W/S/A/D/Q/E mapping has not been confirmed on hardware. The carrier's
  CN10 (5 V, 3.3 V, I2C1, GPIO22) looks like its connector; not confirmed.
- POWER OFF can't cut the power: the SW6 latch keeps the board on (tier 1).
