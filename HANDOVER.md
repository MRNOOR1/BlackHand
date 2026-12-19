# Black Hand OS: handover (2026-12-13)

A small phone OS: calls, SMS, contacts, plus notes, music and voice memos.
It runs on a Raspberry Pi CM4 Lite on the custom "CM4 Marine IO" carrier, and is
built with Buildroot 2024.02.13 in Docker. The rule above all others: simple,
clean code that works, and nothing extra.

---

## 1. Where everything is

### In git (https://github.com/MRNOOR1/BlackHand)
| Branch / tag | What | State |
|---|---|---|
| `rebirth/phase-1` | **the working branch** | local is **29 commits ahead** of `origin/rebirth/phase-1` (ade6d3f). Tiers 5 and 6 are **not pushed**. |
| `main` | merged phase-1 up to ade6d3f (PR #6, d97ee9f) | behind phase-1 |
| tags `tier1-pass` … `tier4-pass` | the commits that passed on the board (304cc19, 432b0b0, 056c9bc, e5ac60b) | pushed |
| tag `pre-rebirth`, branch `park/full-features` (e463dea) | the old full OS before the clean-up: GPS, themes, LoRa, speech-to-text live here | parked |
| `rebirth/full-roadmap` (2217969) | an early attempt at doing all tiers at once; set aside on 2026-11-28 | do not use |
| `rebirth/tier0-cleanup`, `1.83_LCD_update`, `origin/feature/audio` | old | superseded |

**Before migrating:** push `rebirth/phase-1` (`git push origin rebirth/phase-1`), or the
tier 5 and tier 6 work exists only on this Mac.

### NOT in git: copy these by hand
| What | Where | Why it matters |
|---|---|---|
| Wi-Fi credentials | `tier1-boot/wifi.env` (gitignored, a secret) | the image can't join Wi-Fi without it; format in `tier1-boot/README.md` |
| SSH key for the board | `~/.ssh/blackhand`, `~/.ssh/blackhand.pub`, and the `Host 192.168.0.136` entry in `~/.ssh/config` | the only way into the board |
| The blueprint | `~/Downloads/Black Hand OS Phases, Tiers and Architecture.pdf` | the original vision; not in the repo |
| Finder duplicates | `tier7-phone/ui/** 2.c`, `** 2.h` (19 files, untracked) | copies made by Finder; never decided whether to delete |
| Built images | `output/` (2.4 GB) | rebuildable; `output/tier6-sdcard.img` is the latest (commit 9626e56) |
| Build cache | Docker volume `blackhand-cache` | rebuildable; the first `make image` on a new machine takes a few hours |

---

## 2. How to work on it

### Commands
```
make test TIER=7                    # host tests for tiers 0..7, in Docker
make image TIER=6                   # -> output/tier6-sdcard.img (tiers 0..6)
make device-test TIER=6 HOST=<ip>   # on-board checks over SSH, tiers 1..6
make shell                          # a shell in the build container
```
Needs Docker. `tier1-boot/wifi.env` must exist before `make image`.

### Flash (macOS)
```
diskutil list external                          # find the card, e.g. disk6
diskutil unmountDisk /dev/disk6
sudo dd if=output/tier6-sdcard.img of=/dev/rdisk6 bs=4m
cp ~/.ssh/blackhand.pub "/Volumes/NO NAME/authorized_keys"   # or SSH is refused
diskutil eject /dev/disk6
ssh-keygen -R 192.168.0.136
ssh root@192.168.0.136 cat /etc/blackhand/build-id           # confirm the commit
```
Board power: SW1 in the **non-BOOT** position, then press **SW6** (USB-C alone
doesn't boot it). Serial console: P1 header, 115200 8N1.

### Rules
- One tier at a time, lowest unfinished first. A tier depends only on the tiers below it.
- The tier's `README.md` is its spec. If code and README disagree, ask.
- Before changing anything, give a breakdown and wait for a go-ahead.
- Delete before adding. One change per commit; deletions in their own commits;
  `make test` green after each.
- No extra files, docs, scripts or tests unless the task needs them.
- JSON files for storage, never SQLite.
- Only Mohammad verifies on the board and applies `tierN-pass` tags.
- Never commit `wifi.env`, never force-push.

### How a tier is laid out
Each `tierN-*/` folder has: `README.md` (purpose, keys, checks, known issues),
`buildroot.fragment`, sometimes `linux.fragment`, `overlay/`, `services.conf`,
`tests/` (host `Makefile` and on-board `device.sh`), and its source.
`tier0-build/build.sh` stacks tiers 0..N into one Buildroot config. The tier0
test fails if two tiers set the same option.

---

## 3. Status by tier

| Tier | Folder | Gives you | Status |
|---|---|---|---|
| 0 | `tier0-build/` | reproducible build (Docker, Buildroot 2024.02.13) | **done**, approved 2026-11-15 |
| 1 | `tier1-boot/` | kernel, own PID 1, service manager, Wi-Fi, SSH, NTP | **passed**, tag `tier1-pass` (13/13) |
| 2 | `tier2-display/` | tmux session `bh`, 30x17, on tty1 and SSH | **passed**, tag `tier2-pass`. On the carrier there is no panel yet: the UI is the tmux window over SSH |
| 3 | `tier3-plumbing/` | IPC library, `bh-ipc`, storage daemon (JSON under `/data`) | **passed**, tag `tier3-pass` (25/25) |
| 4 | `tier4-ui/` | notcurses UI: home, settings, PIN lock, factory wipe, multitap | **passed**, tag `tier4-pass` (31/31, re-checked on the carrier at d8fa6db) |
| 5 | `tier5-bluetooth/` | Bluetooth, earphones as an ALSA device, the Bluetooth screen, the earphones' mic (HFP) | device-test **44/44 at 8c161d4**; hand checks **not reported**; **no tag**. The HFP microphone was added after that run and is **unproven** |
| 6 | `tier6-apps/` | Notes, Music, Voice Memos; the audio daemon; volume and earphone buttons | **built and host-tested, never on the board**. Image at 9626e56 is ready |
| 7 | `tier7-phone/` | modem, calls, SMS, contacts | **blocked by hardware** (see section 5); host tests pass |

Lines of code (C, shell, Python, start scripts): tier0 140, tier1 707, tier2 154,
tier3 5,862 (includes cJSON), tier4 2,654, tier5 685, tier6 2,092, tier7 5,154.

---

## 4. What was done (the history)

1. **Before Nov 2026:** a full OS ran on a Pi 4, modem included. On the custom
   carrier, problems appeared, and about 23,000 lines of AI-added bloat made them
   hard to find. Saved as `pre-rebirth`.
2. **Rebirth, phase 1 (tiers 0–4), 2026-11-04 → 2026-12-01:** stripped and rebuilt
   tier by tier, each passed on the board. The UI went from 14,263 to 2,219 lines.
   Storage follows the blueprint: `/data/content/…` and `/data/settings/<group>.json`.
   PIN hashed with 20,000 rounds (95 ms per check). Merged to `main` (PR #6).
3. **Carrier findings (from its netlist):** volume buttons are kernel keys
   (VOL+ GPIO25, VOL− GPIO16); no panel connected yet; the modem can't be reached
   (section 5). All in `tier1-boot/README.md` and `tier7-phone/README.md`.
4. **Phase 2 began 2026-12-01: Bluetooth first**, since earphones are the board's
   only sound. Tier 5: firmware, BlueZ, bluez-alsa, `blackhand-bt` daemon,
   Bluetooth screen in Settings > Connectivity. The phone moved up a tier.
5. **2026-12-12: tier 6 apps** (15 commits, e39180a … 9626e56):
   - the phone moved to tier 7; the audio daemon moved to tier 6;
   - multitap typing moved into the tier 4 core (shared by Notes and SMS);
   - storage keeps notes (100 max, 2,000 bytes each);
   - Notes, Music and Memos screens on the home menu;
   - music: MP3 (libmpg123) and WAV from `/data/media/music`, next track plays
     automatically, software volume, earphone and volume buttons;
   - memos: recorded from the earphones' mic to `/data/media/memos/<date>.wav`;
   - the old `bt_route` and file-path IPC methods deleted (they let any client
     read or write any file as root);
   - factory wipe also erases `/data/media`;
   - audit fixes: a stopped memo is no longer reported as cut short; a pause at a
     track's end stays paused; a data race on the playback error.

---

## 5. What is left (the roadmap)

### Now: finish tiers 5 and 6
1. Push `rebirth/phase-1`.
2. Flash `output/tier6-sdcard.img`; confirm build-id `commit=9626e56`.
3. `make device-test TIER=6 HOST=<ip>`.
4. Tier 5 hand checks: pair, sound, kept after reboot, OFF kept, forget,
   **microphone** (the riskiest: never proven on this board).
5. Tier 6 hand checks (`tier6-apps/README.md`): buttons, music, memos, notes.
6. If all pass: tag `tier5-pass` and `tier6-pass`.

### Open findings from the 2026-12-12 audit (not fixed)
3. At 100 notes, a new note can't be saved, so Q can't leave the editor.
   Fix: refuse to open a new note at 100.
4. The audio daemon hand-rolls its socket, replies and two loggers instead of
   using the tier 3 IPC library (~120 lines to remove).
5. Tier 7's `audio_ipc.c` and `audio_policy` still wrap deleted audio methods
   (~250 dead lines). Do it with tier 7.
6. Four screens copy the same title-and-rule drawing (~15 lines).
7. Two memos started in the same second: the second says NO MICROPHONE.

### Next: tier 7, the phone (needs hardware work first)
- **Blocker:** the carrier wires UART2 TX to TX, and the USB switch connects
  USB-C to the modem or the CM4, never the CM4 to the modem. Fix: swap the two
  UART lines on either side of the level shifter U11, or wire the SIM7600 to the
  CM4 over a USB adapter. Don't enable `dtoverlay=uart2` before that.
- Then: device tests for modem, calls, SMS, contacts; call audio through the
  NAU8810 codec (configured by AT commands); remove the dead audio wrappers (5);
  move the SMS draft from `/data/sms-draft.json` into storage, so the factory
  wipe removes it.

### Later (no order agreed)
- **Display:** panel on FPC2 (SPI4, backlight PWM on GPIO12); touch (CST816D, no driver).
- **Keypad:** CN10 is probably the keypad connector; the W/S/A/D/Q/E mapping is
  unconfirmed on hardware.
- **Battery:** read the INA219 on I2C1 instead of the fixed 75 %.
- **Power off:** the SW6 latch can't be released by software.
- **Bluetooth:** a pairing agent (phones and keyboards can't pair); mSBC for
  16 kHz mic; save the volume across restarts.
- **Watchdog:** a hung (not crashed) service isn't restarted.
- **Parked extras** (each a new tier, code on `park/full-features`): GPS, themes,
  LoRa, speech-to-text. Idea floated: Even Realities G2 glasses as a display over BLE.

---

## 6. Known issues worth knowing (from the tier READMEs)
- tmux must stay at 3.3a: notcurses hangs under 3.4.
- The framebuffer is 32 bpp although the panel takes RGB565; never hardcode sizes.
- Storage serves one client at a time; about 400 contacts fit one reply.
- Screens call daemons synchronously while drawing: a slow daemon freezes the UI.
- The 4-digit PIN doesn't encrypt `/data`; the wipe is a delete, not a secure erase.
- Only one Bluetooth sound device is used: the last connected.
- While the HFP mic is on, the earphones drop to phone quality (8 kHz).
- Unsaved note text is lost on power-off.

---

## 7. Notes for whoever picks this up
- The root `README.md` still says "a 240×280 SPI panel"; on the carrier there is
  no panel yet.
- Host tests in Docker can't cover: the board, Bluetooth, MP3 decoding, the
  buttons (no `uinput` in Docker). Those are the hand checks.
- Mohammad flashes and runs SSH to the board.
