# Tier 5 — Bluetooth

**Purpose:** the CM4's Bluetooth radio, with paired earphones as an ALSA device.
The carrier has no speaker or microphone of its own for the CM4 (its codec belongs
to the modem), so for now earphones are the CM4's only sound.

**Builds on:** Tier 1 (kernel, rcS runs `S50-bluetooth`, the service manager runs
the daemons).
**Needed by:** music and voice memos, next. Probably the display too: the Even
Realities G2 glasses talk Bluetooth Low Energy, which BlueZ supports as it is.

## What's here
| Item | Role |
|---|---|
| `linux.fragment` | Bluetooth back on, as modules: `hci_uart` with the Broadcom driver |
| `buildroot.fragment` | the chip's Bluetooth firmware, BlueZ with `bluetoothctl`, bluez-alsa, `speaker-test` |
| `S50-bluetooth` | loads `hci_uart` (no udev), makes `/run/dbus` and the machine id |
| `services.conf` | `dbus-daemon`, `bluetoothd`, `bluealsa` (A2DP out) |
| `main.conf` | `AutoEnable=true`: BlueZ 5.72 leaves the adapter off when the file is missing |

The chip is on UART0, inside the CM4 (GPIO30–33); the CM4's device tree already
enables it. The serial console stays on the mini UART (`ttyS0`, P1).

The driver is a module, not built in: built in, it asks for the chip's firmware
before `/` is mounted, and runs without it. Pairings are kept in
`/var/lib/bluetooth` on the SD card.

## Tests
### Host
None: this tier is packages and configuration. `make image TIER=5` checks that
every option is in the build.

### Device: `make device-test TIER=5 HOST=<ip>`
Runs tiers 1–4 first, then:
| Check | Pass |
|---|---|
| the adapter is there | `/sys/class/bluetooth/hci0` |
| the chip's firmware was loaded | the kernel log has `hci0: … .hcd' Patch` |
| dbus-daemon, bluetoothd, bluealsa running | `pidof` each |
| the adapter is powered | `bluetoothctl show`: `Powered: yes` |
| a scan finds a device | any Bluetooth device switched on nearby |

### By hand (earphones)
| Check | How | Pass |
|---|---|---|
| Pair | earphones in pairing mode; `ssh -t root@<ip> bluetoothctl`, then `scan on`, and with their address `pair`, `trust`, `connect`, `quit` | `Connection successful` |
| Sound | `ssh root@<ip> speaker-test -D plug:bluealsa -t sine -f 440 -c 2 -l 1` | a tone in the left ear, then the right |
| Kept | `ssh root@<ip> reboot`, earphones on | they reconnect (or `bluetoothctl connect <address>` works without pairing again) |

## Known issues
- Earphone microphones (HFP) aren't set up: bluealsa runs A2DP only. Voice memos
  need HFP, which is harder, and lowers the sound to phone quality while it's on.
- Pairing is by hand over SSH until there's a Bluetooth screen.
- Only one Bluetooth sound device at a time is used: `bluealsa` is the last one connected.
