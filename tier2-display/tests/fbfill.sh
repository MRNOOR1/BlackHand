#!/bin/sh
# Host regression tests for tier2-display/overlay/usr/bin/fbfill (T-044, T-083):
#   - BPP=16 (little-endian RGB565 bytes for named colours and hex)
#   - BPP=32 named colours (red, green, blue, white, black)
#   - BPP=24 rejected (non-zero exit)
#   - TMPDIR has zero leftover fbfill temp files after normal run and
#     after interrupted `fbfill cycle` (SIGTERM and SIGINT).
set -eu

FBFILL=../overlay/usr/bin/fbfill
D=$(mktemp -d)
cleanup() { rm -rf "$D"; }
trap cleanup EXIT INT TERM

SYS="$D/sys"
FB="$D/fb"
TMP="$D/tmp"
mkdir -p "$SYS" "$TMP"

fail=0
check() {
    if eval "$2"; then
        echo "  ok   $1"
    else
        echo "  FAIL $1"
        fail=1
    fi
}

set_geom() {
    printf '%s\n' "$1" > "$SYS/stride"
    printf '%s\n' "$2" > "$SYS/virtual_size"
    printf '%s\n' "$3" > "$SYS/bits_per_pixel"
}

check_fill() {
    label="$1"
    color="$2"
    want_size="$3"
    want_hex="$4"
    bytes=$(( ${#want_hex} / 2 ))
    last_off=$(( want_size - bytes ))
    : > "$FB"
    TMPDIR="$TMP" FB="$FB" SYS="$SYS" sh "$FBFILL" "$color"
    sz=$(wc -c < "$FB" | tr -d ' ')
    head_hex=$(od -An -tx1 -N"$bytes" "$FB" | tr -d ' \n')
    tail_hex=$(od -An -tx1 -j"$last_off" "$FB" | tr -d ' \n')
    check "$label (size=$sz, head=$head_hex, tail=$tail_hex)" \
        '[ "$sz" -eq "$want_size" ] && [ "$head_hex" = "$want_hex" ] && [ "$tail_hex" = "$want_hex" ]'
}

# 1. BPP=16 RGB565 little-endian checks (240x280, stride 480 => 134400 bytes)
set_geom 480 240,280 16
check_fill "BPP=16 red -> 00f8"    red    134400 00f8
check_fill "BPP=16 green -> e007"  green  134400 e007
check_fill "BPP=16 blue -> 1f00"   blue   134400 1f00
check_fill "BPP=16 white -> ffff"  white  134400 ffff
check_fill "BPP=16 black -> 0000"  black  134400 0000
check_fill "BPP=16 123456 -> aa11" 123456 134400 aa11

# 2. BPP=32 named colours (240x280, stride 960 => 268800 bytes)
set_geom 960 240,280 32
check_fill "BPP=32 red"   red   268800 0000ff00
check_fill "BPP=32 green" green 268800 00ff0000
check_fill "BPP=32 blue"  blue  268800 ff000000
check_fill "BPP=32 white" white 268800 ffffff00
check_fill "BPP=32 black" black 268800 00000000

# 3. Normal run leaves zero temp files in TMPDIR
check "normal run leaves TMPDIR empty" '[ -z "$(ls -A "$TMP")" ]'

# 4. Unsupported BPP=24 must exit non-zero
set_geom 720 240,280 24
rc=0
TMPDIR="$TMP" FB="$FB" SYS="$SYS" sh "$FBFILL" red 2>/dev/null || rc=$?
check "BPP=24 rejected (rc=$rc)" '[ "$rc" -ne 0 ] && [ -z "$(ls -A "$TMP")" ]'

# 5. Interrupted `fbfill cycle` (SIGTERM and SIGINT) leaves zero temp files in TMPDIR.
# Run via python3 subprocess so SIGINT is not inherited as SIG_IGN from background &.
set_geom 480 240,280 16
for sig in TERM INT; do
    : > "$FB"
    rc=$(python3 - "$FBFILL" "$FB" "$SYS" "$TMP" "$sig" <<'PY'
import os, signal, subprocess, sys, time

fbfill, fb, sysdir, tmpdir, sig_name = sys.argv[1:6]
sig = getattr(signal, "SIG" + sig_name)
env = os.environ.copy()
env["FB"] = fb
env["SYS"] = sysdir
env["TMPDIR"] = tmpdir

p = subprocess.Popen(
    ["sh", fbfill, "cycle"],
    env=env,
    stdout=subprocess.DEVNULL,
    stderr=subprocess.DEVNULL,
)
deadline = time.monotonic() + 5.0
while time.monotonic() < deadline:
    if os.path.getsize(fb) >= 134400:
        break
    time.sleep(0.05)

p.send_signal(sig)
rc = p.wait(timeout=5)
print(rc)
PY
)
    check "fbfill cycle SIG$sig leaves TMPDIR empty (rc=$rc)" \
        '[ "$rc" -ne 0 ] && [ -z "$(ls -A "$TMP")" ]'
done

[ "$fail" -eq 0 ] && echo "PASS: fbfill 16/32 bpp, named colours, BPP=24 rejection, TMPDIR cleanup"
exit "$fail"
