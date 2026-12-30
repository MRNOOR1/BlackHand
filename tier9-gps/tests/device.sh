#!/bin/sh
# Tier 9 on-device checks. Runs ON the device: make device-test TIER=9 HOST=<ip>
# No SIM needed. A position needs the antenna and the open sky: by hand (README).
pass=0 fail=0
check() { d="$1"; shift; if "$@" >/dev/null 2>&1; then echo "  ok   $d"; pass=$((pass+1)); else echo "  FAIL $d"; fail=$((fail+1)); fi; }
gps() { echo "{\"on\":$1}" | bh-ipc modem gps -; }
runs() { echo '{"cmd":"AT+CGPS?"}' | bh-ipc modem at - | grep -q "+CGPS: $1"; }

echo "tier9-gps"
check "the UI has GPS"                   grep -q "Finds where you are" /usr/bin/blackhand-ui
n=0; while [ $n -lt 60 ] && ! bh-ipc modem status | grep -q '"present":true'; do sleep 1; n=$((n+1)); done
bh-ipc modem status | grep -q '"gps":{"on":true' && was=true || was=false
check "GPS turns on"                     gps true
check "  the modem says it runs"         runs 1
check "  the modem gives a position, or none yet" sh -c 'echo "{\"cmd\":\"AT+CGPSINFO\"}" | bh-ipc modem at - | grep -q "+CGPSINFO:"'
check "GPS turns off"                    gps false
sleep 3
check "  the modem says it doesn't run"  runs 0
[ $was = true ] && gps true > /dev/null

echo "tier9-gps: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
