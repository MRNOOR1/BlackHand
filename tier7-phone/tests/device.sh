#!/bin/sh
# Tier 7 on-device checks. Runs ON the device: make device-test TIER=7 HOST=<ip>
# Needs a SIM. Calls, SMS and the ring are checked by hand.
pass=0 fail=0
check() { d="$1"; shift; if "$@" >/dev/null 2>&1; then echo "  ok   $d"; pass=$((pass+1)); else echo "  FAIL $d"; fail=$((fail+1)); fi; }
modem() { bh-ipc modem "$@"; }

echo "tier7-phone"
check "UART2 is off (GPIO0 stays an input)" sh -c '! grep -q "^dtoverlay=uart2" /boot/config.txt'
check "blackhand-modem running"          pidof blackhand-modem
check "blackhand-modem answers"          modem status
# Bring-up can take a press of the power key and the modem's boot: up to a minute.
n=0; while [ $n -lt 60 ] && ! modem status | grep -q '"present":true'; do sleep 1; n=$((n+1)); done
check "the modem answers AT"             sh -c 'bh-ipc modem status | grep -q "\"present\":true"'
check "on the software serial"           sh -c 'bh-ipc modem status | grep -q "\"port\":\"gpio\""'
check "the modem is at 9600 baud"        sh -c 'echo "{\"cmd\":\"AT+IPREX?\"}" | bh-ipc modem at - | grep -q "+IPREX: 9600"'
check "it is a SIM7600"                  sh -c 'echo "{\"cmd\":\"ATI\"}" | bh-ipc modem at - | grep -q SIM7600'
check "the SIM is ready"                 sh -c 'bh-ipc modem status | grep -q "\"sim\":\"ready\""'
n=0; while [ $n -lt 60 ] && ! modem status | grep -q '"registered":true'; do sleep 1; n=$((n+1)); done
check "registered on a network"          sh -c 'bh-ipc modem status | grep -q "\"registered\":true"'
check "there is signal"                  sh -c '! bh-ipc modem status | grep -q "\"signal\":0"'
check "SMS memory is readable (PDU mode)" sh -c 'echo "{\"cmd\":\"AT+CMGL=4\"}" | bh-ipc modem at - | grep -q OK'
check "a bad number is refused"          sh -c '! echo "{\"number\":\"12ab\"}" | bh-ipc modem call.dial -'
check "a bad SMS number is refused"      sh -c '! echo "{\"number\":\"x\",\"body\":\"hi\"}" | bh-ipc modem sms.send -'
check "no call: hang up is refused"      sh -c '! bh-ipc modem call.hangup'

echo "tier7-phone: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
