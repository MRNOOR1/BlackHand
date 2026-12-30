#!/bin/sh
# Tier 8 on-device checks. Runs ON the device: make device-test TIER=8 HOST=<ip>
# The screens themselves are checked by hand (README).
pass=0 fail=0
check() { d="$1"; shift; if "$@" >/dev/null 2>&1; then echo "  ok   $d"; pass=$((pass+1)); else echo "  FAIL $d"; fail=$((fail+1)); fi; }

echo "tier8-phone-apps"
check "the UI has PHONE, MESSAGES, CONTACTS" sh -c 'for s in PHONE MESSAGES CONTACTS "DELETE CONVERSATION?"; do grep -q "$s" /usr/bin/blackhand-ui || exit 1; done'
check "the UI is running"                    pidof blackhand-ui
check "storage keeps the phone settings"     sh -c 'bh-ipc storage settings.get "{\"group\":\"phone\"}"'

echo "tier8-phone-apps: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
