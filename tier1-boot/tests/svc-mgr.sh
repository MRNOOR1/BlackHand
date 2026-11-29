#!/bin/sh
# Runs the service manager for 7.5 s against its own config in $1 (the
# directory its CONFIG_PATH and LOG_DIR were compiled to point at).
#   crash   exits at once      -> restarted with a growing backoff (0,1,2 s)
#   steady  runs, then exits   -> started once, with its arguments, not restarted
#   ghost   does not exist     -> the reason is in its log
D="$1"
rm -rf "$D/log" "$D"/*.count
mkdir -p "$D/log"
printf '#!/bin/sh\necho x >> %s/crash.count\nexit 3\n' "$D" > "$D/crash"
printf '#!/bin/sh\necho "$*" >> %s/steady.count\nexec sleep 6\n' "$D" > "$D/steady"
chmod +x "$D/crash" "$D/steady"
cat > "$D/services.conf" <<EOF
# comment and blank lines are skipped

[crash]
exec    = $D/crash
restart = always
[steady]
exec = $D/steady one   two
[ghost]
exec = $D/does-not-exist
EOF

"$D/svc-mgr" 2> "$D/svc-mgr.out" &
pid=$!
sleep 7.5
{ kill "$pid"; wait "$pid"; } 2>/dev/null

fail=0
check() { if eval "$2"; then echo "  ok   $1"; else echo "  FAIL $1"; fail=1; fi; }
starts=$(grep -c . "$D/crash.count")
check "crash restarted with backoff (starts: $starts, want 3-5)" '[ "$starts" -ge 3 ] && [ "$starts" -le 5 ]'
check "crash exit reason logged" 'grep -q "crash stopped (exit code 3); restarting in 2 s" "$D/svc-mgr.out"'
check "steady started once with its arguments" '[ "$(cat "$D/steady.count")" = "one two" ]'
check "ghost failure in its own log" 'grep -q "cannot run" "$D/log/ghost.log"'
check "ghost not restarted" '[ "$(grep -c "started ghost" "$D/svc-mgr.out")" = 1 ]'
[ "$fail" -eq 0 ] && echo "PASS: service manager start, restart backoff, args, logs"
exit "$fail"
