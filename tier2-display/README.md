# Tier 2 — Display & session

**Purpose:** light the SPI panel and run the tmux session `bh` that hosts the UI on
both the panel (tty1) and SSH.

**Builds on:** Tier 1 (kernel, rcS runs `S30-display`, the service manager runs the tty1 client).
**Needed by:** Tier 4. The UI runs inside the `bh` session.

## What's here
| Item | Role |
|---|---|
| `blackhand-panel/` | `panel.txt` → `panel.bin`, generated at kernel build and linked in (`CONFIG_EXTRA_FIRMWARE`) |
| `linux.fragment` | SPI, DRM `panel-mipi-dbi`, fbdev console, gpio backlight, 8x16 font |
| `config.txt` | `mipi-dbi-spi` overlay: 240×280, write-only, 8 MHz |
| `S30-display` | logs fb geometry, paints the strip below the text grid, disables blanking |
| `services.conf` | `tty1`: `bh-session --tty1`, the panel's view of the session, restarted if it exits. It first detaches any tty1 client left by a service manager that died |
| `bh-session` | the one definition of the session (30×17). Below Tier 4 it shows the build stamp |
| `fbfill` | fills the whole framebuffer with one colour, for checking the panel by eye |

## Panel wiring (dev, header-wired to SPI0)
| Pad | BCM | Pi pin |
|---|---|---|
| DIN | 10 (MOSI) | 19 |
| CLK | 11 (SCLK) | 23 |
| CS | 8 (CE0) | 24 |
| DC | 25 | 22 |
| RST | 27 | 13 |
| BL | 18 | 12 |

MISO isn't connected: the panel is write-only, so there's no read-back or ID check.
The SPI speed is capped by the level shifter (~25 MHz). It's set to 8 MHz.

**These pins clash with the carrier** (its netlist, see tier 1):
| Dev pin | On the carrier it is |
|---|---|
| BL, GPIO18 | the modem's power key (via Q3): a lit backlight holds it pressed |
| DC, GPIO25 | the VOL+ button, to ground |
| RST, GPIO27 | the touch controller's line on FPC2 |
| CS, GPIO8 (SPI0 CE0) | the LoRa radio's chip select |

So before the modem runs on this board, the panel moves to FPC2 (below).

**Carrier FPC2 wiring (not active):** SPI4 with CS 4, MOSI 6, SCLK 7, RST 20, DC 21,
BL 12 (active high, through Q1; GPIO12 is a PWM pin, so it can dim), 240×304. Touch
is on I2C1 with GPIO17 and 27. It needs `dtoverlay=spi0-1cs` and `spi4-1cs`,
because GPIO7 is SPI0 CE1. **GPIO27 is the touch INT on the carrier**, so the dev
RST pin must change when switching. The carrier backlight (10 Ω off 3V3) will be dim.

For the NV3030B fallback panel, point `BLACKHAND_PANEL_SEQUENCE` in
`blackhand-panel/blackhand-panel.mk` at `panel-nv3030b.txt` and rebuild.

## Tests
### Host: `make test TIER=2`
- Both panel sequences (`panel.txt`, `panel-nv3030b.txt`) turn into blobs, and
  `mkpanelbin.py` re-parses its own output. A broken sequence fails here, not in
  the kernel build.
- `fbfill` fills a fake 240×280 XRGB8888 framebuffer (stride 960) to the last
  byte, in B G R X order, and rejects an unknown colour.

### Device: `make device-test TIER=2 HOST=<ip>`
Runs tier 1's checks first, then:
| Check | Pass |
|---|---|
| panel driver bound (fb0) | `/sys/class/graphics/fb0` exists |
| fb0 is 240x280 | `virtual_size` is `240,280` |
| the bh window is 30x17 | tmux `window_width`x`window_height`, whatever is attached |
| tmux session bh exists | `tmux -S /run/blackhand.sock has-session -t =bh` |
| tty1 client attached | `list-clients` shows tty1 |
| tmux server comes back | after `kill-server`, `bh` and the tty1 client are back within 10 s |

The last check restarts whatever runs in the session (from tier 4 on, the UI).

### By eye
| Check | How | Pass |
|---|---|---|
| Panel fills | `ssh root@<ip> fbfill cycle` | red, green, blue, white, black each fill the whole panel |
| Session on the panel | look at the panel after boot | the build stamp (`tier=2`, `commit=`) |
| Same session over SSH | `ssh -t root@<ip> bh-session` | the same screen; detach with Ctrl-b d |

Passed on the device 2026-11-28 at `432b0b0`: 13/13 and 6/6, and all three by eye.

## Known issues
- The fbdev exposes XRGB8888 (32 bpp, stride 960) even though RGB565 goes over the
  wire. Never hardcode framebuffer sizes.
- The panel has rounded corners (radius ≈ 28 px). The UI keeps the outer rows as
  background only.
- Buildroot 2024.02 ships tmux 3.3a. notcurses (the tier 4 UI) hangs under tmux
  3.4, so don't upgrade tmux without checking.
- Touch (CST816D on I2C1) has no driver. That's parked above Tier 5.
