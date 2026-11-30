#!/bin/sh
# Tier 4 on-device checks. Runs ON the device: make device-test TIER=4 HOST=<ip>
pass=0 fail=0
check() { d="$1"; shift; if "$@" >/dev/null 2>&1; then echo "  ok   $d"; pass=$((pass+1)); else echo "  FAIL $d"; fail=$((fail+1)); fi; }
T="tmux -S /run/blackhand.sock"

echo "tier4-ui"
check "blackhand-ui running"             pidof blackhand-ui
# The pane runs the session's restart loop (sh); the UI is its child.
pane=$($T list-panes -t bh -F '#{pane_pid}' 2>/dev/null)
parent=$(awk '{print $4}' /proc/$(pidof blackhand-ui)/stat 2>/dev/null)
check "it runs in the bh session's pane" [ -n "$pane" -a "$parent" = "$pane" ]
check "the screen is drawn"              sh -c "$T capture-pane -p -t bh | grep -q BLACKHAND"
check "the PIN is a verifier in storage" sh -c 'bh-ipc storage settings.get "{\"group\":\"security\"}" | grep -q "\"pin\":\"bhpin2:"'
check "the UI writes nothing past storage" sh -c '[ -z "$(ls /data | grep -v -e content -e settings)" ]'

check "two gpio-keys (the volume buttons)" sh -c '[ "$(ls /sys/bus/platform/drivers/gpio-keys | grep -c button)" = 2 ]'
check "  labelled volume-down and volume-up" sh -c 'cat /proc/device-tree/button@*/key/label | tr "\0" " " | grep -q "volume-down volume-up"'

# The session's loop restarts the UI if it exits.
old=$(pidof blackhand-ui); kill "$old"
n=0; while [ $n -lt 5 ]; do sleep 1; new=$(pidof blackhand-ui); [ -n "$new" ] && [ "$new" != "$old" ] && break; n=$((n+1)); done
check "a killed UI is restarted"         [ -n "$new" -a "$new" != "$old" ]

echo "tier4-ui: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
