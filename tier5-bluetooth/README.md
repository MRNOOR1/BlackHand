# Tier 5 — Bluetooth

**Purpose:** the CM4's Bluetooth radio, with paired earphones as an ALSA device,
and `blackhand-bt`, which the UI uses to turn it on and off, pair and connect.
The carrier has no speaker or microphone of its own for the CM4 (its codec belongs
to the modem), so for now earphones are the CM4's only sound.

**Builds on:** Tier 1 (kernel, rcS runs `S50-bluetooth`, the service manager runs
the daemons) and Tier 3 (IPC, and storage keeps the on/off).
**Needed by:** Tier 6 (music, and voice memos from the earphones' microphone).
Probably the display too: the Even
Realities G2 glasses talk Bluetooth Low Energy, which BlueZ supports as it is.

## What's here
| Item | Role |
|---|---|
| `linux.fragment` | Bluetooth back on, as modules: `hci_uart` with the Broadcom driver |
| `buildroot.fragment` | the chip's Bluetooth firmware, BlueZ with `bluetoothctl`, bluez-alsa, `speaker-test`, `arecord`/`aplay` |
| `S50-bluetooth` | loads `hci_uart` (no udev), makes `/run/dbus` and the machine id |
| `services.conf` | `dbus-daemon`, `bluetoothd`, `bluealsa` (A2DP out, HFP gateway for the earphones' microphone), `blackhand-bt` |
| `blackhand-bt/` | the UI's Bluetooth on `/run/bh-bt.sock`, talking to `bluetoothd` over D-Bus (GIO) |
| `ui/` | the Bluetooth screen; `module.cmake` compiles it into the tier 4 UI, where it registers under Settings > Connectivity |

The chip is on UART0, inside the CM4 (GPIO30–33); the CM4's device tree already
enables it. The serial console stays on the mini UART (`ttyS0`, P1).

The driver is a module, not built in: built in, it asks for the chip's firmware
before `/` is mounted, and runs without it. Pairings are kept in
`/var/lib/bluetooth` on the SD card.

## blackhand-bt
| Method | Does |
|---|---|
| `bt.list {scan}` | on/off and the devices, paired first; `scan: true` keeps a scan going |
| `bt.power {on}` | on or off, saved in storage as `connectivity.bluetooth` |
| `bt.connect {mac}` | pairs and trusts a new device, then connects |
| `bt.disconnect {mac}`, `bt.forget {mac}` | disconnect; unpair |

- BlueZ keeps no on/off across a reboot: at start `blackhand-bt` turns the
  adapter on unless the saved setting says off.
- Actions answer at once and run one at a time; `bt.list` shows the device as
  `busy`, then `failed` if it failed.
- A scan stops 10 s after the last `bt.list {scan: true}`, so a UI that died
  can't leave the radio scanning. No scan while an action runs.
- Pairing is "no input, no output", as earphones pair: there is no agent.
- Device names are cut to printable text: a name can't send the UI's terminal
  control codes.

## The Bluetooth screen
Settings > Connectivity > Bluetooth. The on/off row, then MY DEVICES (paired)
and DEVICES (found by the scan, which runs while the screen is open).
| Key | Does |
|---|---|
| W/S | move; the list scrolls |
| A or E | on/off; connect a device (pairing a new one), or disconnect a connected one |
| D | forget a paired device, after FORGET <name>? |
| Q | back to Connectivity |

A device shows `...` while blackhand-bt works on it, then `CONNECTED` or
`FAILED`. The screen asks blackhand-bt once a second, and the selection follows
its device when the list changes order.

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
| dbus-daemon, bluetoothd, bluealsa, blackhand-bt running | `pidof` each |
| blackhand-bt answers | `bh-ipc bt bt.list` |
| the adapter is powered | `bluetoothctl show`: `Powered: yes` |
| a scan finds a device | any Bluetooth device switched on nearby |
| `bt.power` off, then on | `bluetoothctl show` follows; `connectivity.json` has `"bluetooth"` false, then true |

### By hand (earphones)
| Check | How | Pass |
|---|---|---|
| Pair | earphones in pairing mode; Settings > Connectivity > Bluetooth, select them under DEVICES, A | they move to MY DEVICES, `CONNECTED` |
| Sound | `ssh root@<ip> speaker-test -D plug:bluealsa -t sine -f 440 -c 2 -l 1` | a tone in the left ear, then the right |
| Kept | `ssh root@<ip> reboot`, earphones on | they reconnect, or A on them in MY DEVICES connects without pairing again |
| Off is kept | Bluetooth OFF on the screen, `ssh root@<ip> reboot` | the screen shows OFF; `bluetoothctl show`: `Powered: no` |
| Forget | D on them, A | they leave MY DEVICES; connecting pairs again |
| Microphone | `ssh root@<ip> 'arecord -D bluealsa:PROFILE=sco -f S16_LE -r 8000 -d 5 /tmp/m.wav'`, speak, then `aplay -D plug:bluealsa /tmp/m.wav` | your voice back, 5 s (about 80,000 bytes) |

When a link drops, `btmon -w /tmp/bt.btsnoop` records what the earphones and the
chip said; copy the file off and open it in Wireshark.

## Known issues
- The earphones' microphone (HFP) is unproven on this board. It needs the chip
  to send SCO over HCI (blackhand-bt sends that command at each power on) and
  is 8 kHz (no mSBC in this bluez-alsa build). While it is on, the earphones
  drop to phone quality.
- Devices that pair with a code (phones, keyboards) can't pair yet: there is no
  agent.
- Only one Bluetooth sound device at a time is used: `bluealsa` is the last one connected.
