#!/bin/sh
# Tier 5 on-device checks. Runs ON the device: make device-test TIER=5 HOST=<ip>
pass=0 fail=0
check() { d="$1"; shift; if "$@" >/dev/null 2>&1; then echo "  ok   $d"; pass=$((pass+1)); else echo "  FAIL $d"; fail=$((fail+1)); fi; }

echo "tier5-bluetooth"
check "the adapter is there (hci0)"      [ -e /sys/class/bluetooth/hci0 ]
check "the chip's firmware was loaded"   sh -c "dmesg | grep -q \"hci0: .*hcd' Patch\""
check "dbus-daemon running"              pidof dbus-daemon
check "bluetoothd running"               pidof bluetoothd
check "bluealsa running"                 pidof bluealsa
check "bluealsa is the HFP gateway too"  sh -c 'tr "\0" " " < /proc/$(pidof bluealsa)/cmdline | grep -q hfp-ag'
check "blackhand-bt running"             pidof blackhand-bt
check "blackhand-bt answers"             bh-ipc bt bt.list
check "the adapter is powered"           sh -c 'bluetoothctl show | grep -q "Powered: yes"'
# Needs any Bluetooth device switched on nearby (a phone will do).
bluetoothctl --timeout 10 scan on >/dev/null 2>&1
check "a scan finds a device"            sh -c 'bluetoothctl devices | grep -q "^Device "'
# Off and on again, as the UI does it (connected earphones drop), and the
# choice is saved in storage.
SAVED=/data/settings/connectivity.json
echo '{"on":false}' | bh-ipc bt bt.power - >/dev/null; sleep 2
check "bt.power off: the adapter is off" sh -c 'bluetoothctl show | grep -q "Powered: no"'
check "bt.power off: saved"              grep -q '"bluetooth":[[:space:]]*false' $SAVED
echo '{"on":true}' | bh-ipc bt bt.power - >/dev/null; sleep 2
check "bt.power on: the adapter is on"   sh -c 'bluetoothctl show | grep -q "Powered: yes"'
check "bt.power on: saved"               grep -q '"bluetooth":[[:space:]]*true' $SAVED

echo "tier5-bluetooth: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
