#!/bin/sh
# Host regression tests for T-039, T-042, T-076:
#   1. rcS with LOGDIR=/boot/logs: no cp self-copy error, each log capped once.
#   2. rcS when /boot mount fails: skips /boot/logs write and remount.
#   3. post-build.sh quote stripping: 'a'b' preserved vs "foo" stripped.
#   4. /data on partition 3: put back after a reflash, formatted only when empty.
set -eu

RCS=../overlay/etc/init.d/rcS
POST_BUILD=../post-build.sh
D=$(mktemp -d)
cleanup() { rm -rf "$D"; }
trap cleanup EXIT INT TERM

fail=0
check() { if eval "$2"; then echo "  ok   $1"; else echo "  FAIL $1"; fail=1; fi; }

REAL_TAIL=$(command -v tail)

prep_rcs_case() {
    c="$1"
    mkdir -p "$c/bin" "$c/boot" "$c/dev" "$c/etc/blackhand" "$c/etc/init.d" \
             "$c/root/.ssh" "$c/run" "$c/tmp" "$c/var/lib/blackhand"
    : > "$c/dev/kmsg"
    : > "$c/dev/tty1"
    printf 'tier=1\n' > "$c/etc/blackhand/build-id"
    : > "$c/root/.ssh/authorized_keys"

    for cmd in hostname modprobe sync; do
        printf '#!/bin/sh\nexit 0\n' > "$c/bin/$cmd"
        chmod +x "$c/bin/$cmd"
    done
    cat > "$c/bin/mount" <<EOF
#!/bin/sh
echo "\$*" >> "$c/mount.log"
exit "\${MOCK_MOUNT_RC:-0}"
EOF
    cat > "$c/bin/tail" <<EOF
#!/bin/sh
echo "\$*" >> "$c/tail.log"
exec "$REAL_TAIL" "\$@"
EOF
    chmod +x "$c/bin/mount" "$c/bin/tail"

    sed \
        -e "s|LOGDIR=/var/log/blackhand|LOGDIR=$c/var/log/blackhand|" \
        -e "s|CLOCK=/var/lib/blackhand/clock|CLOCK=$c/var/lib/blackhand/clock|" \
        -e "s|LOG_CAP=2097152|LOG_CAP=1024|" \
        -e "s|/boot|$c/boot|g" \
        -e "s|/data|$c/data|g" \
        -e "s|/run/blackhand-logs|$c/run/blackhand-logs|g" \
        -e "s|/tmp/blackhand-logs.XXXXXX|$c/tmp/blackhand-logs.XXXXXX|g" \
        -e "s|/dev/kmsg|$c/dev/kmsg|g" \
        -e "s|/dev/tty1|$c/dev/tty1|g" \
        -e "s|/dev/mmcblk0|$c/dev/mmcblk0|g" \
        -e "s|/sys/class/block|$c/sys|g" \
        -e "s|/root|$c/root|g" \
        -e "s|/etc/init.d/S|$c/etc/init.d/S|g" \
        -e "s|/etc/blackhand/build-id|$c/etc/blackhand/build-id|g" \
        -e '/^( while sleep /d' \
        "$RCS" > "$c/rcS"
}

# Case 1: /var/log/blackhand unwritable -> LOGDIR=/boot/logs; no self-copy, cap once.
C1="$D/case1"
prep_rcs_case "$C1"
mkdir -p "$C1/var/log" "$C1/boot/logs"
: > "$C1/var/log/blackhand"   # regular file forces ENOTDIR even under root
dd if=/dev/zero bs=2048 count=1 2>/dev/null | tr '\0' 'X' > "$C1/boot/logs/oversize.log"
: > "$C1/tail.log"
rc=0
PATH="$C1/bin:$PATH" MOCK_MOUNT_RC=0 sh "$C1/rcS" > "$C1/rcS.out" 2>&1 || rc=$?
wait
oversize_sz=$(wc -c < "$C1/boot/logs/oversize.log" | tr -d ' ')
tail_hits=$(grep -c "oversize.log" "$C1/tail.log" || true)
check "rcS exits 0 when LOGDIR=/boot/logs" '[ "$rc" -eq 0 ]'
check "rcS skips cp self-copy when LOGDIR=/boot/logs" '! grep -qiE "same file|cp:" "$C1/boot/logs/last-boot.log" "$C1/rcS.out"'
check "rcS caps /boot/logs/oversize.log once ($oversize_sz <= 1024, hits=$tail_hits)" '[ "$oversize_sz" -eq 1024 ] && [ "$tail_hits" -eq 1 ]'
check "rcS does not remount /boot ro while LOGDIR=/boot/logs" '! grep -q "remount,ro" "$C1/mount.log"'

# Case 2: /boot mount fails -> skips /boot/logs write and falls back to /run.
C2="$D/case2"
prep_rcs_case "$C2"
mkdir -p "$C2/var/log/blackhand"
rc=0
PATH="$C2/bin:$PATH" MOCK_MOUNT_RC=1 sh "$C2/rcS" > "$C2/rcS.out" 2>&1 || rc=$?
wait
check "rcS /boot mount failure skips /boot/logs write" '[ "$rc" -eq 0 ] && [ ! -e "$C2/boot/logs" ] && grep -q "did not mount" "$C2/var/log/blackhand/last-boot.log"'

C3="$D/case3"
prep_rcs_case "$C3"
mkdir -p "$C3/var/log"
: > "$C3/var/log/blackhand"
rc=0
PATH="$C3/bin:$PATH" MOCK_MOUNT_RC=1 sh "$C3/rcS" > "$C3/rcS.out" 2>&1 || rc=$?
wait
check "rcS /boot mount failure with ro /var falls back to /run without touching /boot" '[ "$rc" -eq 0 ] && [ ! -e "$C3/boot/logs" ] && [ -f "$C3/run/blackhand-logs/last-boot.log" ]'

# Case 4: /data on partition 3. Stand-ins log what would touch the card; partx
# makes the partition appear, starting at MOCK_START.
data_case() {
    c="$D/part-$1"
    prep_rcs_case "$c"
    mkdir -p "$c/var/log/blackhand" "$c/sys/mmcblk0p3"
    : > "$c/dev/mmcblk0"
    for cmd in sfdisk mkfs.ext4 fsck.ext4; do
        printf '#!/bin/sh\necho "%s $*" >> "%s/card.log"\n' "$cmd" "$c" > "$c/bin/$cmd"
    done
    cat > "$c/bin/partx" <<EOF
#!/bin/sh
echo "partx \$*" >> "$c/card.log"
: > "$c/dev/mmcblk0p3"
echo "\${MOCK_START:-2097152}" > "$c/sys/mmcblk0p3/start"
EOF
    # Like the real blkid -p -o export: the partition entry always, then
    # whatever it found inside.
    cat > "$c/bin/blkid" <<EOF
#!/bin/sh
echo "DEVNAME=\$3"
echo "PART_ENTRY_NUMBER=3"
[ -n "\$MOCK_TYPE" ] && echo "TYPE=\$MOCK_TYPE"
[ -n "\$MOCK_LABEL" ] && echo "LABEL=\$MOCK_LABEL"
[ -n "\$MOCK_PTTYPE" ] && echo "PTTYPE=\$MOCK_PTTYPE"
exit "\${MOCK_BLKID_RC:-0}"
EOF
    chmod +x "$c/bin/"*
    : > "$c/card.log"
    PATH="$c/bin:$PATH" sh "$c/rcS" > "$c/rcS.out" 2>&1 || true
    wait
}
mounted_data() { grep -q "mmcblk0p3 $c/data" "$c/mount.log"; }

data_case fresh
check "data: a fresh card gets partition 3 at 1 GiB, a new filesystem, mounted" \
    'grep -q "sfdisk --append --no-reread" "$c/card.log" && grep -q "partx --add --nr 3" "$c/card.log" && grep -q "mkfs.ext4 -q -L bh-data" "$c/card.log" && mounted_data'
MOCK_TYPE=ext4 MOCK_LABEL=bh-data data_case reflash
check "data: after a reflash the entry is put back, nothing formatted, checked, mounted" \
    'grep -q "partx --add" "$c/card.log" && ! grep -q mkfs "$c/card.log" && grep -q "fsck.ext4 -p" "$c/card.log" && mounted_data'
MOCK_TYPE=vfat MOCK_LABEL=PHOTOS data_case foreign
check "data: another filesystem there is left alone and not mounted" \
    '! grep -q mkfs "$c/card.log" && ! mounted_data && grep -q "holds something else" "$c/var/log/blackhand/last-boot.log"'
MOCK_PTTYPE=dos data_case nested
check "data: a partition table inside is left alone" \
    '! grep -q mkfs "$c/card.log" && ! mounted_data'
MOCK_BLKID_RC=8 data_case unsure
check "data: blkid failing never formats" \
    '! grep -q mkfs "$c/card.log" && ! mounted_data'
MOCK_START=4096 data_case moved
check "data: a partition 3 that doesn't start at 1 GiB is left alone" \
    '! grep -q mkfs "$c/card.log" && ! mounted_data && grep -q "does not start at 1 GiB" "$c/var/log/blackhand/last-boot.log"'

# Case 3: post-build.sh quote stripping on synthetic temp wifi.env (never touching repo wifi.env).
PB="$D/pb"
mkdir -p "$PB/target/etc"
cp "$POST_BUILD" "$PB/post-build.sh"
printf 'root:*:0:0:99999:7:::\n' > "$PB/target/etc/shadow"
cat > "$PB/wifi.env" <<'EOF'
BLACKHAND_WIFI_SSID="foo"
BLACKHAND_WIFI_PSK='a'b'pass1234'
EOF
env -u BLACKHAND_WIFI_SSID -u BLACKHAND_WIFI_PSK bash "$PB/post-build.sh" "$PB/target" > "$PB/pb.out" 2>&1
expected_ssid="666f6f"
expected_psk=$(python3 -I -c 'import hashlib; print(hashlib.pbkdf2_hmac("sha1", b"\x27a\x27b\x27pass1234\x27", b"foo", 4096, 32).hex())')
check "post-build.sh strips matching \"foo\" and preserves 'a'b'pass1234'" \
    'grep -q "ssid=$expected_ssid" "$PB/target/etc/wpa_supplicant.conf" && grep -q "psk=$expected_psk" "$PB/target/etc/wpa_supplicant.conf"'

[ "$fail" -eq 0 ] && echo "PASS: rcS /boot fallback, /data partition, post-build quote stripping"
exit "$fail"
