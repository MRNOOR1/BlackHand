#!/bin/sh
# Host regression test for T-030: rcS opens logs with >> (O_APPEND) so
# cap_logs truncation never leaves sparse NUL holes from a live writer.
set -eu

RCS=../overlay/etc/init.d/rcS
D=$(mktemp -d)
writer=""
cleanup() {
    if [ -n "$writer" ]; then
        kill "$writer" 2>/dev/null || true
        wait "$writer" 2>/dev/null || true
    fi
    rm -rf "$D"
}
trap cleanup EXIT INT TERM

fail=0
check() { if eval "$2"; then echo "  ok   $1"; else echo "  FAIL $1"; fail=1; fi; }

check "rcS opens last-boot.log with >>" 'grep -q "exec >> \"\$LOGDIR/last-boot.log\"" "$RCS"'
check "rcS opens dmesg.log with >>" 'grep -q "cat /dev/kmsg >> \"\$LOGDIR/dmesg.log\"" "$RCS"'

LOGDIR="$D/log"
mkdir -p "$LOGDIR"
LOG_CAP=$(sed -n 's/^LOG_CAP=\([0-9][0-9]*\).*/\1/p' "$RCS")
[ -n "$LOG_CAP" ]
eval "$(sed -n '/^cap_logs()/,/^}/p' "$RCS")"

# Live writer holding a single >> (O_APPEND) fd open across cap_logs runs.
(
    exec >> "$LOGDIR/dmesg.log"
    dd if=/dev/zero bs=4096 count=640 2>/dev/null | tr '\0' 'A'
    i=0
    while :; do
        printf 'post-cap-line-%04d\n' "$i"
        sleep 0.02
        i=$((i + 1))
    done
) &
writer=$!

tries=0
while [ "$(wc -c < "$LOGDIR/dmesg.log" 2>/dev/null || echo 0)" -le "$LOG_CAP" ]; do
    tries=$((tries + 1))
    [ "$tries" -lt 250 ] || { echo "  FAIL writer never exceeded LOG_CAP"; exit 1; }
    sleep 0.02
done

cap_logs 2>/dev/null
lines_before=$(grep -c 'post-cap-line-' "$LOGDIR/dmesg.log" || true)
tries=0
while [ "$(grep -c 'post-cap-line-' "$LOGDIR/dmesg.log" || true)" -le "$lines_before" ]; do
    tries=$((tries + 1))
    [ "$tries" -lt 250 ] || { echo "  FAIL writer did not append after cap_logs"; exit 1; }
    sleep 0.02
done

kill "$writer" 2>/dev/null || true
wait "$writer" 2>/dev/null || true
writer=""

cap_logs 2>/dev/null
size=$(wc -c < "$LOGDIR/dmesg.log" | tr -d ' ')
nuls=$(tr -cd '\000' < "$LOGDIR/dmesg.log" | wc -c)

check "dmesg.log capped at <= LOG_CAP ($size <= $LOG_CAP)" '[ "$size" -gt 0 ] && [ "$size" -le "$LOG_CAP" ]'
check "dmesg.log has zero NUL bytes after live O_APPEND cap" '[ "$nuls" -eq 0 ]'
check "dmesg.log kept post-cap O_APPEND lines" 'grep -q "post-cap-line-" "$LOGDIR/dmesg.log"'

[ "$fail" -eq 0 ] && echo "PASS: rcS cap_logs with live O_APPEND writer"
exit "$fail"
