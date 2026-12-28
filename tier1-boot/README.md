# Tier 1 — Boot & access

**Purpose:** power on into our own PID 1, supervise services, and be reachable over
Wi-Fi + SSH. A boot you can't reach can't be tested, so access lives here too.

**Builds on:** Tier 0.
**Needed by:** everything. Higher tiers add `SNN-*` start-up scripts, entries in
`services.conf` and overlay files.

## Hardware
CM4 Lite (SD boot) on the BlackHand carrier: the EasyEDA Pro project "CM4 Marine
IO", 2026-05-16, three sheets (CM4, SIM7600G, POWER). What follows is read from its
netlist.
- **SW1** must be in the **non-BOOT** position, or the CM4 waits for USB boot. Its
  other pole also picks where the USB-C port goes, the modem or the CM4 (tier 7).
- **SW6 is a hardware latch.** A press turns on the CM4's 5 V regulator; holding
  it (a 33 µF / 200 kΩ timer, a few seconds) forces it off. USB-C power alone
  doesn't boot the board. No CM4 pin reads SW6 or can release the latch.
- **Serial console:** P1 header (pin 1 GND, 2 RX, 3 TX), 3.3 V, 115200 8N1.
  `cmdline.txt` has `quiet loglevel=1`; remove both to see the kernel boot.
- **No ethernet:** Wi-Fi is the only network.
- **Power:** USB-C (CH221K sink, BQ25302 charger) or Qi wireless (BQ51050) charges
  the battery. A TPS2121 picks USB or battery for the system rail, which feeds the
  latched 5 V regulator (CM4), an always-on 4.2 V regulator (modem) and an always-on
  3.3 V regulator (the latch). SW5 disconnects the battery.

What the carrier wires to each CM4 GPIO:
| GPIO | Use |
|---|---|
| 0, 1 | UART2 to the modem, through a level shifter (wired TX-to-TX, tier 7) |
| 2, 3 | I2C1: INA219 battery monitor, FPC2 (touch), CN9, CN10 |
| 4, 6, 7 | SPI4 to the panel on FPC2 (CS, MOSI, SCLK) |
| 5, 8–11, 13, 19, 26 | the LoRa radio (reset, SPI0, DIO0–2), parked |
| 12 | the FPC2 panel's backlight (a PWM pin) |
| 14, 15 | UART0, the P1 serial console |
| 16, 25 | VOL−, VOL+ (buttons to ground, 100 kΩ pull-ups; `config.txt` `gpio-key` overlays 114/115, `CONFIG_KEYBOARD_GPIO=y`) |
| 17, 27 | FPC2, the touch controller |
| 18, 23, 24 | the modem's power key, reset and flight mode |
| 20, 21 | the FPC2 panel's reset and DC |
| 22 | CN10, with 5 V, 3.3 V and I2C1 (probably the keypad, not confirmed) |

The microSD slot is on the CM4's SD interface; FPC1 carries DSI1 and I2C0, for a
DSI display. The modem and call audio are in tier 7, the panel in tier 2.

## Boot flow
1. `init=/sbin/blackhand-init` in `cmdline.txt` makes our binary PID 1.
   Buildroot installs no init of its own (`BR2_INIT_NONE`).
2. `blackhand-init` mounts `/proc /sys /dev/pts /dev/shm /run /tmp` and runs `rcS`.
3. `rcS` sets the hostname, mounts `/boot` (`nosuid,nodev,noexec,umask=077`),
   rotates the logs, starts the kernel-log stream, restores the clock, loads the
   Wi-Fi driver, installs and removes `/boot/authorized_keys`, runs every
   `/etc/init.d/SNN-*` in name order, copies pre-network `last-boot.log` to
   `/boot/logs/`, and remounts `/boot` read-only.
4. `blackhand-init` starts `blackhand-svc-mgr`, and restarts it if it dies
   (it gives up after 6 deaths in a minute).
5. `blackhand-svc-mgr` starts `/etc/blackhand/services.conf` in order and restarts
   each service that exits, with a backoff of 0, 1, 2, 4, 8, 16, then 30 s.
   Tier 1's services: `wpa_supplicant`, `udhcpc`, `ntpd` (the clock; there is no
   RTC), `dropbear`.

## Getting in
1. Before building, create `tier1-boot/wifi.env` (gitignored):
   ```
   BLACKHAND_WIFI_SSID=MyNetwork
   BLACKHAND_WIFI_PSK=my passphrase
   ```
2. After flashing, copy your **public** key to the FAT partition as `authorized_keys`
   (it is installed to `/root/.ssh/authorized_keys` and removed from `/boot` on boot).
3. Find the IP in your router's DHCP table (or `udhcpc.log` on the device), then
   `ssh root@<ip>`. After a fresh flash, clear the old key with `ssh-keygen -R <ip>`.

## Logs
| Where | What |
|---|---|
| `/var/log/blackhand/last-boot.log` | `rcS` output; a pre-network snapshot goes to `/boot/logs/` before `/boot` is remounted `ro` |
| `/var/log/blackhand/dmesg.log` | kernel log, including init and the service manager |
| `/var/log/blackhand/<service>.log` | each service's output |

Each boot moves the previous logs to `*.prev.log`. Every file is capped at 2 MB.

## Tests
### Host: `make test TIER=1`
- Restart policy (`selftest.c`): backoff 0, 1, 2, 4, 8, 16, then 30 s; init gives
  up after 6 deaths in a minute and forgets them after the minute.
- The real service manager (`svc-mgr.sh`), against a crashing, a steady and a
  missing service:
  - a crashing service is restarted with backoff, and its exit reason is logged
  - a steady service is started once, with its arguments
  - a missing program's failure is in its own log, and it is not restarted

### Device: `make device-test TIER=1 HOST=<ip>`
| Check | Pass |
|---|---|
| PID 1 is blackhand-init | `/proc/1/comm` |
| service manager running | `pidof blackhand-svc-mgr` |
| root filesystem is read-write | `/` mounted `rw` |
| `/boot` mounted (vfat) | in `/proc/mounts` |
| `/var/log` is on the SD card | not a tmpfs, not a link |
| boot log reached ready | `Black Hand OS ready` in `last-boot.log` |
| kernel log is being written | `init: rcS done` in `dmesg.log` |
| build stamp present | `tier=` in `/etc/blackhand/build-id` |
| wlan0 has an IPv4 address | `ip -4 addr show wlan0` |
| dropbear runs with keys only | `-s` on its command line |
| clock set from the network | the year is after 2025, within 60 s (ntpd needs Wi-Fi and DNS first) |
| host key is on the SD card | `/etc/dropbear/dropbear_ed25519_host_key` |
| two gpio-keys (the volume buttons) | two `button` devices bound to `gpio-keys` |
|   labelled volume-down and volume-up | their device-tree labels |
| a killed service is restarted | `udhcpc` is back with a new PID within 5 s |

### By hand
| Check | How | Pass |
|---|---|---|
| Service manager restarts | `ssh root@<ip> 'kill $(pidof blackhand-svc-mgr)'`, then `ssh root@<ip> pidof blackhand-svc-mgr` | back within 60 s, new PID |
| Reboot | `ssh root@<ip> reboot`, wait a minute, `ssh root@<ip> uptime` | no host-key warning, up 1-2 min |
| Fresh flash | flash again, `ssh root@<ip>` | a new host key (warning expected) |

Passed on the device 2026-11-28 at `304cc19`, tagged `tier1-pass`: 13/13, the
service manager back in ~40 s, the reboot kept the host key.

## Known issues
- No liveness watchdog: a hung service (as opposed to one that exits) is not restarted.
- If the service manager dies, init kills its services before restarting them, so
  Wi-Fi reconnects and SSH is back after about 30 s (measured on the device).
- `/boot` (FAT, no journal) is mounted `nosuid,nodev,noexec,umask=077` during
  early boot and remounted read-only (`ro`) after copying `logs/last-boot.log`
  and consuming `/boot/authorized_keys`.
- Carrier errata (no software fix): PD charging asks for 9 V, which the charger
  can't supply. The request is set by R52 (20 kΩ) on the CH221K's CFG pin.
- POWER OFF halts the CM4, but the SW6 latch keeps the board powered, and the
  modem's 4.2 V rail is never off, so the battery drains until SW6 is held.
