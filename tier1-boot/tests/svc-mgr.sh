#!/bin/sh
# Runs the service manager for 7.5 s against its own config in $1 (the
# directory its CONFIG_PATH and LOG_DIR were compiled to point at).
#   crash    exits at once      -> restarted with a growing backoff (0,1,2 s)
#   stable   fails twice, runs > STABLE_SEC, fails -> backoff resets to 0 s
#   steady   runs, then exits   -> started once, with its arguments, not restarted
#   ghost    does not exist     -> the reason is in its log
#   baduser  unknown user       -> exits 127 with reason in its log
#   gooduser user = root (when root) -> runs cleanly after privilege drop
D="$1"
rm -rf "$D/log" "$D"/*.count "$D/who"
mkdir -p "$D/log"
printf '#!/bin/sh\necho x >> %s/crash.count\nexit 3\n' "$D" > "$D/crash"
printf '#!/bin/sh\necho x >> %s/stable.count\nn=$(wc -l < %s/stable.count)\nif [ "$n" -eq 3 ]; then sleep 11; fi\nexit 1\n' "$D" "$D" > "$D/stable"
printf '#!/bin/sh\necho "$*" >> %s/steady.count\ncat >/dev/null || exit 9\necho stdout-ok\nexec sleep 6\n' "$D" > "$D/steady"
printf '#!/bin/sh\nid -u\n' > "$D/who"
chmod +x "$D/crash" "$D/stable" "$D/steady" "$D/who"
cat > "$D/services.conf" <<EOF
# comment and blank lines are skipped

[crash]
exec          = $D/crash
restart       = always
restart_delay = 5
[stable]
exec    = $D/stable
restart = always
[steady]
exec = $D/steady one   two
[ghost]
exec = $D/does-not-exist
[baduser]
exec = $D/who
user = bh_no_such_user
[bad/name]
exec = $D/who
[bad..name]
exec = $D/who
EOF

if [ "$(id -u)" -eq 0 ]; then
    cat >> "$D/services.conf" <<EOF
[gooduser]
exec = $D/who
user = root
EOF
fi

"$D/svc-mgr" 0<&- 1>&- 2> "$D/svc-mgr.out" &
pid=$!
sleep 16.5
{ kill "$pid"; wait "$pid"; } 2>/dev/null

fail=0
check() { if eval "$2"; then echo "  ok   $1"; else echo "  FAIL $1"; fail=1; fi; }
starts=$(grep -c . "$D/crash.count")
check "crash restarted with backoff (starts: $starts, want 3-6)" '[ "$starts" -ge 3 ] && [ "$starts" -le 6 ]'
stable_zero=$(grep -c "stable stopped (exit code 1); restarting in 0 s" "$D/svc-mgr.out" || true)
stable_starts=$(grep -c . "$D/stable.count")
check "STABLE_SEC resets backoff to 0 s after 11 s run" 'grep -q "stable stopped (exit code 1); restarting in 1 s" "$D/svc-mgr.out" && [ "$stable_zero" -eq 2 ] && [ "$stable_starts" -ge 4 ]'
check "restart_delay did not clobber restart" 'grep -q "ignoring config line: restart_delay = 5" "$D/svc-mgr.out"'
check "crash exit reason logged" 'grep -q "crash stopped (exit code 3); restarting in 2 s" "$D/svc-mgr.out"'
check "steady started once with its arguments" '[ "$(cat "$D/steady.count")" = "one two" ]'
check "closed 0/1 in parent keeps child stdin/stdout/log intact" 'grep -q "^stdout-ok$" "$D/log/steady.log" && grep -q "steady stopped (exit code 0)" "$D/svc-mgr.out"'
check "ghost failure in its own log" 'grep -q "cannot run" "$D/log/ghost.log"'
check "ghost not restarted" '[ "$(grep -c "started ghost" "$D/svc-mgr.out")" = 1 ]'
check "unknown user exits 127 and logs reason" 'grep -q "unknown user bh_no_such_user" "$D/log/baduser.log" && grep -q "baduser stopped (exit code 127)" "$D/svc-mgr.out"'
check "invalid service names (/ and ..) rejected" 'grep -q "ignoring invalid service name: bad/name" "$D/svc-mgr.out" && grep -q "ignoring invalid service name: bad..name" "$D/svc-mgr.out"'
if [ "$(id -u)" -eq 0 ]; then
    check "valid user = root starts cleanly" 'grep -q "^0$" "$D/log/gooduser.log" && grep -q "gooduser stopped (exit code 0)" "$D/svc-mgr.out"'
fi
[ "$fail" -eq 0 ] && echo "PASS: service manager start, restart backoff, args, logs"
exit "$fail"
