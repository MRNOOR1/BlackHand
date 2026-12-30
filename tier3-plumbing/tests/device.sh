#!/bin/sh
# Tier 3 on-device checks. Runs ON the device: make device-test TIER=3 HOST=<ip>
pass=0 fail=0
check() { d="$1"; shift; if "$@" >/dev/null 2>&1; then echo "  ok   $d"; pass=$((pass+1)); else echo "  FAIL $d"; fail=$((fail+1)); fi; }

echo "tier3-plumbing"
check "blackhand-storage running"      pidof blackhand-storage
check "storage answers"                sh -c 'bh-ipc storage ping | grep -q pong'
check "/data is private to root"       sh -c '[ -z "$(find /data -maxdepth 1 -perm /077)" ] && [ -z "$(find /data/content /data/settings -perm /077)" ] && { [ ! -d /data/media ] || [ -z "$(find /data/media -maxdepth 1 -type d -perm /077)" ]; }'
check "a setting round-trips"          sh -c 'bh-ipc storage settings.set "{\"group\":\"connectivity\",\"key\":\"device_test\",\"value\":1}" && bh-ipc storage settings.get "{\"group\":\"connectivity\"}" | grep -q "\"device_test\":1"'

old=$(pidof blackhand-storage); kill "$old"
n=0; while [ $n -lt 5 ]; do sleep 1; new=$(pidof blackhand-storage); [ -n "$new" ] && [ "$new" != "$old" ] && break; n=$((n+1)); done
check "storage restarted after kill"   [ -n "$new" -a "$new" != "$old" ]
sleep 1
check "setting survived the restart"   sh -c 'bh-ipc storage settings.get "{\"group\":\"connectivity\"}" | grep -q "\"device_test\":1"'

echo "tier3-plumbing: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
