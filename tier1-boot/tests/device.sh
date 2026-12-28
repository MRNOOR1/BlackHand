#!/bin/sh
# Tier 1 on-device checks. Runs ON the device: make device-test TIER=1 HOST=<ip>
pass=0 fail=0
check() { d="$1"; shift; if "$@" >/dev/null 2>&1; then echo "  ok   $d"; pass=$((pass+1)); else echo "  FAIL $d"; fail=$((fail+1)); fi; }
log=/var/log/blackhand

echo "tier1-boot"
check "PID 1 is blackhand-init"          [ "$(cat /proc/1/comm)" = blackhand-init ]
check "PID 1 feeds the hardware watchdog" sh -c 'ls -l /proc/1/fd | grep -q /dev/watchdog'
check "service manager running"          pidof blackhand-svc-mgr
check "root filesystem is read-write"    sh -c 'grep " / " /proc/mounts | grep -q " rw"'
check "/boot mounted (vfat)"             sh -c 'grep -q " /boot vfat " /proc/mounts'
check "/data is partition 3 (kept by a reflash)" sh -c 'grep -q "^/dev/mmcblk0p3 /data ext4 " /proc/mounts'
check "a second system slot for updates, nothing on trial" sh -c '[ "$(cat /sys/class/block/mmcblk0p4/start)" = 1048576 ] && [ -x /usr/bin/bh-update ] && ! bh-update trial'
check "/var/log is on the SD card"       sh -c '! grep -q " /var " /proc/mounts && ! grep -q " /var/log " /proc/mounts && [ ! -L /var/log ]'
check "boot log reached ready"           grep -q "Black Hand OS ready" $log/last-boot.log
check "kernel log is being written"      grep -q "init: rcS done" $log/dmesg.log
check "build stamp present"              grep -q "^tier=" /etc/blackhand/build-id
check "wlan0 has an IPv4 address"        sh -c 'ip -4 addr show wlan0 | grep -q inet'
check "wpa_supplicant answers on its control socket" sh -c 'wpa_cli -p /run/wpa_supplicant -i wlan0 status | grep -q wpa_state=COMPLETED'
check "dropbear runs with keys only"     sh -c 'tr "\0" " " < /proc/$(pidof -s dropbear)/cmdline | grep -q " -s"'
# ntpd sets the clock once Wi-Fi and DNS are up, up to a minute after boot.
n=0; while [ "$(date +%Y)" -le 2025 ] && [ $n -lt 60 ]; do sleep 1; n=$((n+1)); done
check "clock set from the network"      [ "$(date +%Y)" -gt 2025 ]
check "host key is on the SD card"       [ -s /etc/dropbear/dropbear_ed25519_host_key ]
check "two gpio-keys (the volume buttons)" sh -c '[ "$(ls /sys/bus/platform/drivers/gpio-keys | grep -c button)" = 2 ]'
check "  labelled volume-down and volume-up" sh -c 'cat /proc/device-tree/button@*/key/label | tr "\0" " " | grep -q "volume-down volume-up"'

# The service manager restarts a service that dies. udhcpc is safe to kill:
# the address it leased stays on wlan0. (Killing the service manager itself
# would end this SSH session; that check is by hand, see the README.)
old=$(pidof udhcpc); kill $old
n=0; while [ $n -lt 5 ]; do sleep 1; new=$(pidof udhcpc); [ -n "$new" ] && [ "$new" != "$old" ] && break; n=$((n+1)); done
check "a killed service is restarted"    [ -n "$new" -a "$new" != "$old" ]

echo "tier1-boot: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
