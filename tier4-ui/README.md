# Tier 4 — UI

**Purpose:** the notcurses UI: home, settings, the lock (hand white) and PIN, and
the keypad. With tier 5 in the build, Settings has Connectivity > Bluetooth; with
tier 6, Notes joins the home menu; with tier 7, the phone apps do.

**Builds on:** Tier 2 (it runs in the `bh` tmux session) and Tier 3 (IPC, and
storage keeps its settings and PIN).
**Needed by:** Tier 5, whose Bluetooth screen (`tier5-bluetooth/ui/`), Tier 6,
whose apps (`tier6-apps/ui/`), and Tier 7, whose phone apps (`tier7-phone/ui/`),
are compiled into it.

## What's here
| Item | Role |
|---|---|
| `notcurses/` | notcurses 3.0.11: no multimedia, no C++, no GPM |
| `config.txt`, `linux.fragment` | the carrier's volume buttons as kernel keys: VOL− GPIO16 (114), VOL+ GPIO25 (115), `gpio-keys` built in |
| `blackhand-ui/src/` | the UI (CMake), 30×17 grid, about 2,200 lines |
| `main.c` | the loop: draw the current screen, read a key, hand it to the screen |
| `screens/` | home (with the lock screen and PIN prompt) and settings |
| `services/` | settings and the PIN (both in storage), the theme, and multitap text entry (SMS, notes) |
| `bh_skin.c`, `frame_renderer.c`, `draw_utils.c` | the border, status strip, rules, list rows and popups |
| `ui-ipcs/storage_ipc.c` | the UI's calls to storage |

The phone apps are compiled in only when `BR2_PACKAGE_BLACKHAND_MODEM=y`
(`blackhand-ui.mk` passes `PHONE_UI_DIR`; the code sees `BLACKHAND_PHONE`).
`main.c` reaches them through the `phone_*` hooks in `tier7-phone/ui/phone.h`.
The Bluetooth screen likewise, when `BR2_PACKAGE_BLACKHAND_BT=y` (`BT_UI_DIR`,
`BLACKHAND_BT`): Settings shows Connectivity, which opens `SCREEN_BLUETOOTH`.
And tier 6's apps, when `BR2_PACKAGE_BLACKHAND_AUDIO=y` (`APPS_UI_DIR`,
`BLACKHAND_APPS`): NOTES on the home menu opens `SCREEN_NOTES`.

## Keys
W/S move, A accepts, D is the destructive action (reject, delete, backspace),
Q goes back, E opens or saves. Digits are text only: dial, multitap, PIN. On
home, digits open the menu items in order. Unlock: Q then E within 2 s, then
the PIN.

## Settings and the PIN
| What | Where (storage) |
|---|---|
| night mode, screen timeout | `settings/appearance.json`: `night_mode`, `timeout_sec` |
| the lock (hand white) | `settings/security.json`: `hand_white` |
| the PIN | `settings/security.json`: `pin` = `bhpin2:<rounds>:<salt>:<hash>`, PBKDF2-SHA256, 20000 rounds |

- Settings are kept in memory and each change is written through. A failed write
  shows SETTINGS NOT SAVED.
- Storage and the UI are both services, and storage may answer later. Until it
  has, **the phone counts as locked and no PIN is accepted**. Loading is retried
  once a second.
- The default PIN `0000` is written only when storage answers and has no PIN, so
  a slow storage can never replace a real PIN. A PIN value that doesn't parse is
  never overwritten and nothing unlocks against it.
- A check takes about 95 ms on the CM4 (600000 rounds took 2.8 s, with the UI
  waiting). The rounds only slow someone who has the SD card, and a 4-digit PIN
  can't stop them at any count; the lockout is what stops guessing: two wrong
  PINs are free, then each one locks the prompt for 5 s more, up to 60 s.
- An older `bhpin1:` PIN (600000 rounds) still unlocks and is saved as `bhpin2`
  the first time it does.
- The factory wipe (Security > WHITE WIPE, after the PIN) is one `storage.wipe`,
  then the defaults and `0000` are written back.
- The UI writes nothing in `/data` itself.

## Tests
### Host: `make test TIER=4`
- `test_pin.c`, against the real storage daemon:
  - storage down: nothing unlocks, nothing written
  - storage up with no PIN: `0000` is written
  - a change: only its verifier is stored
  - the PIN survives a restart (a fresh process)
  - storage down at start: the real PIN is not replaced
  - an older `bhpin1` PIN unlocks and is upgraded to `bhpin2`
  - an unreadable PIN value unlocks nothing and is never overwritten
- `ui.sh`: the real UI, built from the sources `CMakeLists.txt` lists, in a
  30×17 tmux window on the real storage daemon:
  - storage down: the phone stays locked
  - storage up, first boot: unlocked home
  - dark mode on, saved in `appearance.json`, kept after a UI restart
  - dark mode applied when the UI starts before storage answers
  - lock; a wrong PIN refused; `0000` unlocks
  - only the PIN's verifier is stored
  - the factory wipe goes home and storage is back to defaults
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
| two gpio-keys (the volume buttons) | two `button` devices bound to `gpio-keys` |
|   labelled volume-down and volume-up | their device-tree labels |
| a killed UI is restarted | a new PID within 5 s |

### By hand (on the panel)
| Check | How | Pass |
|---|---|---|
| UI at boot | power on | home (first boot) or the lock screen |
| Every key | W S A D Q E and the digits on home and in settings | each does what Keys above says |
| Lock and PIN | Settings > Security > HAND WHITE, then Q, E, `0000` | locks; a wrong PIN says WRONG PIN; `0000` unlocks |
| Auto-lock | leave it alone for 60 s | the lock screen |
| Settings kept | turn dark mode on, `ssh root@<ip> reboot` | still dark after the reboot |
| Volume buttons | `ssh -t root@<ip> 'hexdump -C /dev/input/event0'`, press VOL+; then `event1` and VOL− (`-t`: through a pipe hexdump holds its output) | lines appear on each press and release (Ctrl-C to stop) |

Passed on the device 2026-11-29 at `e5ac60b`: 13/13, 6/6, 6/6 and 6/6, and by
hand: auto-lock, lock and unlock, a quick PIN (95 ms measured), dark mode. The
keys were driven over SSH (`bh-session`); the board's own keypad is still to try.

## Known issues
- The status strip's signal and battery are fixed placeholders (3 bars, 75 %).
  The carrier has an INA219 battery monitor on I2C1 (a 4 mΩ shunt, R39), so a real
  reading is possible; the strip doesn't read the modem's signal either.
- Screens make synchronous IPC calls while drawing, so a slow daemon freezes the UI.
- No brightness control. The dev panel's backlight is plain GPIO; on the carrier's
  FPC2 it is GPIO12, a PWM pin, so dimming is possible once the panel moves there.
- The 4-digit PIN is low entropy and doesn't encrypt `/data`.
- The volume buttons are kernel key events: the UI reads keys from tmux, so it
  doesn't see them. With tier 6 in the build the audio daemon reads them.
- The keypad W/S/A/D/Q/E mapping has not been confirmed on hardware. The carrier's
  CN10 (5 V, 3.3 V, I2C1, GPIO22) looks like its connector; not confirmed.
- POWER OFF can't cut the power: the SW6 latch keeps the board on (tier 1).
