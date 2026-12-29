# Tier 9 — GPS

**Purpose:** the GPS screen: where the phone is, from the modem's own satellite
receiver. No SIM, no network, no map.

**Builds on:** Tier 7 (the modem daemon turns the receiver on and off and reads
the position), Tier 8 (the build order only) and Tier 4 (the UI it is built into).
**Needed by:** nothing.

## What's here
| Item | Role |
|---|---|
| `ui/screen_gps.c`, `ui/module.cmake` | the screen, added to the tier 4 UI |
| `Config.in`, `buildroot.fragment` | `BR2_PACKAGE_BLACKHAND_GPS`: the UI builds it in (no package of its own) |

Needs a GNSS antenna on CN4 (the modem's own antenna is on CN5).

## GPS
| Key | Does |
|---|---|
| A or E | turn it on or off |
| Q | home. It stays on: home and the lock screen show GPS ON |

| Shows | When |
|---|---|
| SEARCHING and for how long | on, no position yet. The first takes minutes, in the open: indoors it may never come |
| HERE, the position, height and speed | the position is under 6 s old |
| SEARCHING and for how long, the position muted | it lost the satellites: where the phone was then |
| NO MODEM, PHONE UNAVAILABLE | the modem doesn't answer, or its daemon doesn't run |

It is off after a restart, and turning it off forgets the position.

## Tests
### Host: `make test TIER=9`
`ui.sh` runs the real UI (a 30×17 tmux window), storage and modem daemon, with
tier 8's fake modem: on, off, a position in each hemisphere, lost satellites, a
call coming in meanwhile, and the modem and the daemon restarting.

### On the board: `make device-test TIER=9 HOST=<ip>`
The UI has the screen; the modem's receiver turns on, answers and turns off.

### By hand on the board
- Antenna on CN4, outside: GPS, A; within some minutes it says HERE; compare
  with your phone's map.
- Walk: the position and speed follow. Go inside: SEARCHING, with the last place.
- With it on, call the board: it rings as always.

## Not done yet
- A faster first position with help from the network (`AT+CGPSXE`): it needs
  mobile data.
