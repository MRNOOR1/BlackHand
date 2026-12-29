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
   Buildroot installs no init of its own (`BR2_INIT_NONE`). The kernel builds
   from a pinned commit tarball verified against `patches/linux/linux.hash`
   (`BR2_DOWNLOAD_FORCE_CHECK_HASHES=y`), with `CONFIG_KEYBOARD_GPIO=y` built in
   and `config.txt` enabling `enable_uart=1` and the two `gpio-key` overlays
   (`volume-down` on GPIO16 key 114, `volume-up` on GPIO25 key 115).
2. `blackhand-init` mounts `/proc /sys /dev/pts /dev/shm /run /tmp` (`MS_NOEXEC`
   and `size=` caps on tmpfs) and runs `rcS`.
3. `rcS` sets the hostname, mounts `/boot` (`nosuid,nodev,noexec,umask=077`),
   rotates the logs, mounts `/data` (below), starts the kernel-log stream, restores the clock, loads the
   Wi-Fi driver, installs and removes `/boot/authorized_keys`, runs every
   `/etc/init.d/SNN-*` in name order, copies pre-network `last-boot.log` to
   `/boot/logs/`, and remounts `/boot` read-only.
4. `blackhand-init` starts `blackhand-svc-mgr`, and restarts it if it dies
   (it gives up after 6 deaths in a minute).
   It also feeds the hardware watchdog: the board restarts itself when the
   kernel is stuck for 16 s, PID 1 for 60 s, or `rcS` for 5 minutes. A kernel
   panic restarts it after 10 s (`panic=10`). A kernel stuck before PID 1 starts
   needs the power button.
5. `blackhand-svc-mgr` starts `/etc/blackhand/services.conf` in order, optionally
   dropping privileges via `user = <name>` (`initgroups`/`setgid`/`setuid` +
   `PR_SET_NO_NEW_PRIVS`), and restarts each service that exits, with a backoff
   of 0, 1, 2, 4, 8, 16, then 30 s (`STABLE_SEC = 10` resets backoff).
   Tier 1's services: `wpa_supplicant` (WPA2-PSK/CCMP, `ieee80211w=1`; its
   control socket in `/run/wpa_supplicant` is what tier 4's Wi-Fi screen uses),
   `wpa_cli` (`bh-wifi-event` restarts `udhcpc` when a network is joined, so it
   asks that one for an address), `udhcpc`, `ntpd` (the clock; there is no RTC), `dropbear` (`-s -j -k -T 3`).
   `post-build.sh` locks `root` to `!` in `/etc/shadow` and creates `0700`
   `/data` and `/etc/dropbear`.

## The data partition
`/data` (contacts, SMS, notes, settings, music, memos) is partition 3, from
1 GiB to the end of the card, and is **not in the image**. The image ends
before 1 GiB (`post-image.sh` fails the build otherwise), so flashing with `dd`
leaves the data where it is. `dd` does rewrite the partition table, so at boot
`rcS`:
- puts partition 3 back at 1 GiB if it is missing (`sfdisk --append`, then
  `partx --add`), without formatting;
- formats it (`mkfs.ext4 -L bh-data`) only when `blkid -p` finds no filesystem
  at all; one with another type or label, a start other than 1 GiB, or an unsure
  `blkid` is left alone;
- runs `fsck.ext4 -p` and mounts it on `/data` (`nosuid,nodev,noexec`).

When it can't, `/data` stays a folder on the root partition, which a reflash
erases; `last-boot.log` says why. Flash with `dd`: Raspberry Pi Imager hasn't
been checked to leave the rest of the card alone.

## Updates over Wi-Fi
The normal way to put a new version on the phone: `make image TIER=N`, then
`make update TIER=N HOST=<ip>`. No card to pull, and `/data` isn't touched. The
card has two slots, each a kernel with its root filesystem:

| Slot | Kernel, overlays, `cmdline.txt` | Root |
|---|---|---|
| a (where `dd` puts an image) | `/boot` | partition 2 |
| b | `/boot/b` | partition 4, 512 MiB to 1 GiB; `rcS` makes it |

`bh-update` writes the slot that isn't running, reads it back from the card to
compare it with what was sent, copies in what the phone made itself outside
`/data` (`/root/.ssh`, the SSH host key, the clock, the paired earphones), and
starts it **once** (the Pi firmware's `tryboot`): `config.txt`
still names the old slot. `make update` keeps the new version when it answers
over SSH. If it doesn't, any restart is back on the old one, and the phone
restarts by itself: at once on a kernel panic, or after 5 minutes when nobody
kept it. Its logs are then in the other slot: `mount /dev/mmcblk0p4 /mnt` (or
`p2`).

The firmware (`start4.elf`) and the CM4's bootloader aren't updated; `dd` a new
image for those. After a `dd` the phone runs slot a.

## Getting in
1. Before building, create `tier1-boot/wifi.env` (gitignored):
   ```
   BLACKHAND_WIFI_SSID=MyNetwork
   BLACKHAND_WIFI_PSK=my passphrase
   ```
   Other networks are joined on the phone (tier 4) and kept in `/data`.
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
  up after 6 deaths in a minute, forgets them after the minute, and resets
  `window_start` when `deaths == 0` at `t=55..61`.
- Init supervisor (`test_init_supervisor.c`): reaps the whole `-old` process
  group before respawn, retries `fork() == -1`, and honors `RestartGuard`
  exhaustion.
- The real service manager (`svc-mgr.sh`):
  - a crashing service is restarted with backoff, and its exit reason is logged
  - `STABLE_SEC` (10 s) resets backoff to 0 s after an 11 s run
  - unknown config keys (`restart_delay = 5`) do not clobber `restart`
  - a steady service is started once, with its arguments, even with closed parent
    stdin/stdout FDs (`0<&- 1>&-`)
  - a missing program's failure is in its own log, and it is not restarted
  - `user =` rejects unknown users (exit 127 logged) and drops privileges cleanly
    when run as root; invalid service names (`/` and `..`) are ignored
- Boot log capture (`rcs-logs.sh`): `rcS` opens logs with `>>` (`O_APPEND`) so
  `cap_logs` never leaves NUL holes under a live writer.
- Boot scripts (`boot-scripts.sh`): `rcS` handles `LOGDIR=/boot/logs` without
  self-copy errors, skips `/boot/logs` if `/boot` fails to mount, puts
  partition 3 back and formats it only when nothing is there (fresh card,
  reflash, another filesystem, an unsure `blkid`, a moved start), adds
  partition 4 only after partition 3, and
  `post-build.sh` strips matching outer quotes in `wifi.env` while preserving
  interior quotes. `bh-update`, with files for partitions: from slot a to b and
  back, on trial until kept, no second update on top of a trial, and one that
  arrives cut short, or that the card kept differently, changes nothing that runs.

### Device: `make device-test TIER=1 HOST=<ip>`
| Check | Pass |
|---|---|
| PID 1 is blackhand-init | `/proc/1/comm` |
| PID 1 feeds the hardware watchdog | it holds `/dev/watchdog` open |
| service manager running | `pidof blackhand-svc-mgr` |
| root filesystem is read-write | `/` mounted `rw` |
| `/boot` mounted (vfat) | in `/proc/mounts` |
| `/data` is partition 3 | `/dev/mmcblk0p3 /data ext4` in `/proc/mounts` |
| a second system slot for updates, nothing on trial | partition 4 starts at 512 MiB; `bh-update trial` says no |
| `/var/log` is on the SD card | not a tmpfs, not a link |
| boot log reached ready | `Black Hand OS ready` in `last-boot.log` |
| kernel log is being written | `init: rcS done` in `dmesg.log` |
| build stamp present | `tier=` in `/etc/blackhand/build-id` |
| wlan0 has an IPv4 address | `ip -4 addr show wlan0` |
| wpa_supplicant answers on its control socket | `wpa_cli status` says `COMPLETED` |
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
| Update | `make update TIER=N HOST=<ip>`, twice (into b, then into a) | "kept: commit=…" each time; notes, contacts and earphones still there |
| Failed update | `make update` again, Ctrl-C at "waiting for the phone", wait 7 minutes | `ssh root@<ip> cat /proc/cmdline` names the same `root=` as before the update |
| Watchdog | `ssh root@<ip> 'sync; echo 0 > /proc/sys/kernel/panic; echo c > /proc/sysrq-trigger'` crashes the kernel and leaves it stuck | back over SSH within two minutes, without touching it |
| Data kept | write a note, flash again, open NOTES | the note is still there |

Passed on the device 2026-11-28 at `304cc19`, tagged `tier1-pass`: 13/13, the
service manager back in ~40 s, the reboot kept the host key.

## Known issues
- A hung service (as opposed to one that exits) is not restarted; the watchdog
  covers only the kernel and PID 1.
- Updates ran on the board twice on 2026-12-29, from an older system whose init
  had no trial start, so that step was done by hand: 5929f81 had no Wi-Fi and the
  board went back by itself, 88f7b63 was kept. An update started by the new init,
  and the watchdog, haven't run on it yet.
- If the service manager dies, init kills its services before restarting them, so
  Wi-Fi reconnects and SSH is back after about 30 s (measured on the device).
- `/boot` (FAT, no journal) is mounted `nosuid,nodev,noexec,umask=077` during
  early boot and remounted read-only (`ro`) after copying `logs/last-boot.log`
  and consuming `/boot/authorized_keys`.
- Carrier errata (no software fix): PD charging asks for 9 V, which the charger
  can't supply. The request is set by R52 (20 kΩ) on the CH221K's CFG pin.
- POWER OFF halts the CM4, but the SW6 latch keeps the board powered, and the
  modem's 4.2 V rail is never off, so the battery drains until SW6 is held.
