# Black Hand OS

BlackHand is a phone operating system with its own startup, services and
terminal-style interface, written in C and run entirely from a keyboard. I built it
from scratch for a Raspberry Pi CM4 and a custom carrier board. The next version
moves it to a phone that already exists, the Unihertz Titan 2 Elite, locked down so
that BlackHand is the only system you use.

3D render of the first BlackHand carrier board 
<img width="1399" height="868" alt="image" src="https://github.com/user-attachments/assets/039e935e-4edd-4b63-9296-5fa9eaf4ae5b" />


## Why I built it
I've always wanted to make my own phone. After finishing university I had the time to
try, and I wanted a project that would teach me embedded and low-level programming
properly. The goal was a secure, privacy-focused phone, which is why the board has a
physical kill switch.

## Building it from scratch
**Raspberry Pi first.** My background is in software, so I began with separate modules,
such as a modem and speakers, wired to a Raspberry Pi. That proved the idea could work.

**Then a custom board.** I had no hardware design experience, so I set the requirements
and an engineer drew the schematics. Five boards cost about $1,200.

**The phone software is my own,** on top of Linux and a few open-source libraries.
Building it meant learning how each layer of a phone works:

- **Startup:** a custom PID 1 and a service manager that restarts anything that fails
- **System image:** a reproducible Linux build with Docker and Buildroot
- **Display:** bringing up an SPI panel and drawing a full interface in text
- **Services:** separate daemons for storage, modem and audio, talking over an IPC library
- **Phone:** calls, SMS and contacts, down to the commands sent to the modem

## What the first board taught me
I got about 80% of the way through moving the software onto the board before its
problems added up:

| Problem | Detail |
|---|---|
| Battery safety | Nothing on the board stops the battery from overcharging, which is a fire and explosion risk |
| Call audio | Bluetooth and wired headphones work for playback and recording, but the modem handles calls on its own, so a call can't go to Bluetooth |
| Display power | An early check suggests the display's power lines could cause faults. Not confirmed |
| LoRa | Planned as a big part of the device, but the module was never fitted to the board |
| Experience | I'm not an electrical engineer, and finding the right parts was hard |

> **Warning:** don't charge a battery with this version of the board.

Problems like these are normal in a first version, and they can be fixed. The
difference is cost. A software bug costs me time, but every hardware fix means paying
for new boards and waiting a couple of months. **Money is the reason I'm moving to
existing hardware.** The design and what I learned come with me.

## BlackHand on the Titan 2 Elite
I looked at my Apple Watch first, but Apple's hardware is too locked down. The
[Titan 2 Elite](https://www.unihertz.com/products/titan-2-elite) suits BlackHand
because it has a physical keyboard, and it can be locked to one system without
breaking into it.

### Not another app
BlackHand won't sit next to your other apps, waiting to be opened. It will take over the
phone:

- The phone starts into BlackHand.
- Android's home screen, app switcher and notifications are turned off.
- Nothing opens unless BlackHand allows it.
- Calls, messages and contacts use BlackHand's own screens. Emergency calls are the one
  exception.

Android is still there underneath, running the hardware. BlackHand will be installed as
an Android package and given control of the whole device, using the same feature companies
use for dedicated work phones. What you see and use is BlackHand.

### Design choices
| Choice | Why |
|---|---|
| Lock Android down instead of replacing it | Calls, charging and power management keep working, and there's far less risk of breaking the phone |
| Leave the bootloader locked | The phone's own security stays intact, and nothing has to be flashed |
| Build the Titan UI in Kotlin & Jetpack Compose | Carry over the look, layouts and ideas from the CM4, not the C code; let Android handle the lock screen, contacts, telecom and message stores |
| Let Android run the modem, audio and battery | My board struggled with these, and the phone already does them safely |
| Keep the built-in dialer for emergency calls | Android always sends emergency calls through it, so BlackHand must never block it |

The trade-off is control. On the CM4 I control every layer. On the Titan,
the layers below BlackHand belong to Android and Unihertz.

## Roadmap
The CM4 version is the base, and the Titan 2 Elite version lives in `titan2/`.

1. **Lockdown first (Tiers 0–2).** Lock the device to BlackHand as Device Owner and
   open the phone's own dialer, messages and camera so it's usable early.
2. **Terminal UI & settings (Tiers 3–4).** Replace the bare screen with a simple
   Jetpack Compose terminal UI, BlackHand Settings and HAND WHITE.
3. **Contacts, notes, calls and texts (Tiers 5–6).** Bring contacts, notes, calls
   and SMS into BlackHand on top of Android's own stores and telecom APIs.
4. **Real hardware & daily lock (Tiers 7–8).** Move onto the Titan 2 Elite, allow
   only approved apps, keep them updated and close out the lockdown.
5. **UI rebuild (Tier 9).** Rebuild the `ui/` layer properly once everything
   underneath is solid.


## Tiers
A small phone OS for the CM4 on the BlackHand carrier: Buildroot, its own PID 1,
a few single-purpose daemons, and a notcurses UI on a 240×280 SPI panel.

The system is a pyramid. Each tier depends only on the ones below it, and is
built and tested before the next one is started.

| Tier | Folder | What it gives you |
|---|---|---|
| 0 | `tier0-build/` | reproducible image build (Docker, Buildroot 2024.02.13) |
| 1 | `tier1-boot/` | kernel, PID 1, service manager, Wi-Fi, SSH |
| 2 | `tier2-display/` | SPI panel, tmux session `bh` on tty1 and SSH |
| 3 | `tier3-plumbing/` | IPC library, storage daemon |
| 4 | `tier4-ui/` | notcurses UI: home, settings, PIN lock |
| 5 | `tier5-bluetooth/` | Bluetooth radio, earphones as an ALSA device, the Bluetooth screen |
| 6 | `tier6-apps/` | notes, music, voice memos; the audio daemon |
| 7 | `tier7-phone/` | the modem daemon: calls and SMS over the SIM7600 |
| 8 | `tier8-phone-apps/` | PHONE, MESSAGES and CONTACTS screens |
| 9 | `tier9-gps/` | the GPS screen: where the phone is |

Parked: extras (themes, LoRa, speech-to-text). They are on branch
`park/full-features` and tag `pre-rebirth`, and each will come back as its own tier.

Each tier folder has a `README.md` (purpose, links, known issues) and `tests/`.

## Use
```
make image TIER=1                  # -> output/tier1-sdcard.img (tiers 0..1)
make test TIER=9                   # host tests for tiers 0..9
make update TIER=9 HOST=<ip>       # puts the last image on the phone, over Wi-Fi
make device-test TIER=1 HOST=<ip>  # on-device checks over SSH
```
Needs Docker. Put Wi-Fi credentials in `tier1-boot/wifi.env` first (see
`tier1-boot/README.md`).

**Update:** `make image`, then `make update`. The Mac sends the new version over
Wi-Fi, and one that fails to start goes back to the old one
(`tier1-boot/README.md`).

**Flash** only a blank card, or one that no longer starts: write
`output/tierN-sdcard.img` to it with `dd`, then copy your SSH public key to its
boot partition as `authorized_keys`. `/data` is its own partition past the
image, so a reflash keeps it.
