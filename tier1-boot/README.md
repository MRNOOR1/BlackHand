# Tier 1 — Boot & access

**Purpose:** power on into our own PID 1, supervise services, and be reachable over
Wi-Fi + SSH. A boot you can't reach can't be tested, so access lives here too.

**Builds on:** Tier 0.
**Needed by:** everything. Higher tiers add `SNN-*` start-up scripts, entries in
`services.conf` and overlay files.

## Hardware
CM4 Lite (SD boot) on the BlackHand carrier.
- **SW1** must be in the **non-BOOT** position, or the CM4 waits for USB boot.
- Press **SW6** to power on; USB-C power alone doesn't boot it.
- **Serial console:** P1 header (pin 1 GND, 2 RX, 3 TX), 3.3 V, 115200 8N1.
  `cmdline.txt` has `quiet loglevel=1`; remove both to see the kernel boot.
- **No ethernet:** Wi-Fi is the only network.

## Boot flow
1. `init=/sbin/blackhand-init` in `cmdline.txt` makes our binary PID 1.
   Buildroot installs no init of its own (`BR2_INIT_NONE`).
2. `blackhand-init` mounts `/proc /sys /dev/pts /dev/shm /run /tmp` and runs `rcS`.
3. `rcS` sets the hostname, mounts `/boot`, rotates the logs, starts the kernel-log
   stream, restores the clock, loads the Wi-Fi driver, installs
   `/boot/authorized_keys`, then runs every `/etc/init.d/SNN-*` in name order.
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
2. After flashing, copy your **public** key to the FAT partition as `authorized_keys`.
3. Find the IP in your router or in `logs/last-boot.log` on the FAT partition, then
   `ssh root@<ip>`. After a fresh flash, clear the old key with `ssh-keygen -R <ip>`.

## Logs
| Where | What |
|---|---|
| `/var/log/blackhand/last-boot.log` | `rcS` output; a copy goes to `/boot/logs/` |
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
- `/boot` (FAT, no journal) is mounted read-write for the boot log copy.
- Carrier errata (no software fix): PD charging asks for 9 V, which the charger
  can't supply.
