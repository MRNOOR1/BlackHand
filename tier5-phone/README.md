# Tier 5 — Phone

**Purpose:** calls, SMS and contacts over the SIM7600 modem, plus the volume control
calls need.

**Builds on:** Tier 3 (modem writes history to storage) and Tier 4 (the phone
screens are in the UI).
**Needed by:** nothing yet. Media, Bluetooth and extras come back above this.

## What's here
| Item | Role |
|---|---|
| `blackhand-modem/` | daemon on `/run/bh-modem.sock`: AT commands, URCs, calls, SMS, GPS |
| `blackhand-audio/` | daemon on `/run/bh-audio.sock`: ALSA volume and status |
| `ui/` | the PHONE, SMS and CONTACTS apps, compiled into the tier 4 UI when tier 5 is in the build; `phone.c` is how the UI reaches them. Moved here unchanged from tier 4, not cleaned yet |
| `linux.fragment` | USB serial (option driver), ALSA bcm2835 + USB audio |
| `S60-audio` | picks the USB card or onboard card 0, writes `/etc/asound.conf`, sets mixer levels with `amixer` |
| `services.conf` | starts audio, then modem |

## Hardware (blocker)
On the current carrier, **the CM4 can't reach the modem by either route** (read
from the carrier's netlist, see tier 1):
- **UART2:** TX is wired to TX. The schematic labels CM4 pin 35 `UART2_TX` and pin
  36 `UART2_RX`, but pin 35 is GPIO1 (UART2's receive) and pin 36 is GPIO0 (its
  transmit). Don't enable `dtoverlay=uart2`: two outputs would fight on GPIO0.
  The level shifter between them (U11, TXS0102) works both ways, so swapping the
  two lines on either side fixes it. Software can't: UART2 is only on GPIO0/1.
- **USB:** the USB switch (U7, FSUSB42) connects the **USB-C port** to the modem or
  to the CM4, never the CM4 to the modem. SW1 drives it. So with SW1 in the right
  position a computer on USB-C talks to the modem directly (which position is
  not confirmed; a SIMCom device appears on the computer when it is).

Until the board is reworked, this tier can only be checked on the host, or with
the modem on a USB adapter wired straight to the CM4.

The rest of the modem's wiring:
| What | How |
|---|---|
| Power key, reset, flight mode | GPIO18, GPIO23, GPIO24, each through an N-FET (high = pressed) |
| Supply | 4.2 V from its own regulator, always on |
| SIM | the nano-SIM slot (CARD2); no card-detect line |
| Antennas | main (CN5) and GNSS (CN4); the diversity pin (AUX) isn't connected. CN3 is the LoRa antenna |
| Network LED | NETLIGHT drives LED3 |
| Call audio | the modem's PCM bus runs a NAU8810 codec (U9): speaker CN6, earpiece CN7, mic CN8. Only the modem's own I2C bus programs the codec, so enabling it is modem configuration (AT commands), not a rework |

## Tests
- Host: `make test TIER=5` covers modem → storage history writes, the SMS draft
  round trip, GPS parsing and the WAV writer.
- **Gate (on device):** a real call out and in, SMS both ways, history persisting,
  and a ringtone on an incoming call.

## Work still to do in this tier (not done yet)
- Cut the audio daemon down to volume + status: playback, recording, WAV and
  `bt_route` belong to parked tiers. Then `asound.conf` has one writer.
- Remove GPS from the modem (parked) and the `/dev/blackhand-modem-at` fallback in
  `serial_utility.c` (lines 28 and 56). That symlink came from udev, which isn't
  used.
- Add a ringtone. Today an incoming call only changes the screen.

## Known issues
- Dispatch is single-threaded and blocking. A slow AT command can stall modem IPC
  (capped at about 60 s).
- Call audio isn't set up: the hardware path exists (modem PCM to the NAU8810
  codec, above) but the modem isn't configured to use it. Mute (`A`) is UI-only.
- No per-message SMS delete in the backend.
- A failed history write can still lose an SMS (no durable retry).
- Incoming calls don't duck other audio, and `/tmp/bh-audio-card` couples rcS to
  the audio daemon.
