#!/bin/sh
# Tier 2 on-device checks. Runs ON the device: make device-test TIER=2 HOST=<ip>
pass=0 fail=0
check() { d="$1"; shift; if "$@" >/dev/null 2>&1; then echo "  ok   $d"; pass=$((pass+1)); else echo "  FAIL $d"; fail=$((fail+1)); fi; }
T="tmux -S /run/blackhand.sock"

echo "tier2-display"
check "panel driver bound (fb0)"         [ -d /sys/class/graphics/fb0 ]
check "fb0 is 240x280"                   grep -qx 240,280 /sys/class/graphics/fb0/virtual_size
check "the bh window is 30x17"           [ "$($T display -p -t bh '#{window_width}x#{window_height}')" = 30x17 ]
check "tmux session bh exists"           $T has-session -t =bh
check "tty1 client attached"             sh -c "$T list-clients | grep -q tty1"

# Killing the tmux server ends the tty1 client; the service manager restarts
# it and it creates the session again. (From tier 4 on this restarts the UI.)
$T kill-server
n=0; while [ $n -lt 10 ]; do sleep 1; $T list-clients 2>/dev/null | grep -q tty1 && break; n=$((n+1)); done
check "tmux server comes back"           sh -c "$T has-session -t =bh && $T list-clients | grep -q tty1"

echo "tier2-display: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
