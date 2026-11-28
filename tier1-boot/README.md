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
- Host: `make test TIER=1` checks the restart policy, and runs the real service
  manager against a crashing, a steady and a missing service.
- Device: `make device-test TIER=1 HOST=<ip>` checks PID 1, the service manager,
  mounts, logs on the SD card, the build stamp, Wi-Fi, the clock, dropbear with
  keys only, the host key, and that a killed service is restarted.
- **Gate (by hand):**
  1. `kill $(pidof blackhand-svc-mgr)`. SSH drops; within 60 s you can log in
     again and `pidof blackhand-svc-mgr` shows a new PID.
  2. `reboot`. The device comes back with SSH and the same host key.
  3. After a fresh flash the host key is different.

## Known issues
- Not yet verified on the device.
- No liveness watchdog: a hung service (as opposed to one that exits) is not restarted.
- If the service manager dies, init kills its services before restarting them, so
  Wi-Fi reconnects and SSH is back after about 30 s (measured on the device).
- `/boot` (FAT, no journal) is mounted read-write for the boot log copy.
- Carrier errata (no software fix): PD charging asks for 9 V, which the charger
  can't supply.
