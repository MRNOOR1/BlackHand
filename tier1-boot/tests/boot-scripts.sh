#!/bin/sh
# Host regression tests for T-039, T-042, T-076:
#   1. rcS with LOGDIR=/boot/logs: no cp self-copy error, each log capped once.
#   2. rcS when /boot mount fails: skips /boot/logs write and remount.
#   3. post-build.sh quote stripping: 'a'b' preserved vs "foo" stripped.
#   4. /data on partition 3: put back after a reflash, formatted only when empty;
#      partition 4, the second slot, only once partition 3 is there.
#   5. bh-update: a new version goes to the other slot, starts on trial, is kept
#      or not; one that arrives broken changes nothing.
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
[ "\$3" != "\$MOCK_NO_PART" ] || exit 1
: > "$c/dev/mmcblk0p\$3"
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
MOCK_NO_PART=3 data_case nodata
check "slot b: partition 4 is added after partition 3, never instead of it" \
    '[ "$(grep -c "partx --add --nr 4" "$D/part-fresh/card.log")" = 1 ] && ! grep -q "nr 4" "$c/card.log"'

# Case 5: bh-update, with folders and files standing in for the partitions.
U="$D/update"
mkdir -p "$U/bin" "$U/boot/overlays" "$U/mnt" "$U/dev" "$U/new/overlays" "$U/root/.ssh" "$U/etc/blackhand"
for f in boot new; do
    for n in Image bcm2711-rpi-cm4.dtb overlays/README; do echo "$f $n" > "$U/$f/$n"; done
    echo "root=/dev/mmcblk0p2 rootwait=10" > "$U/$f/cmdline.txt"
done
echo "kernel=Image" > "$U/boot/config.txt"
echo "new=1" > "$U/new/config.new"
echo "my key" > "$U/root/.ssh/authorized_keys"
echo "commit=new" > "$U/etc/blackhand/build-id"
for cmd in mount umount fsck.ext4 sync; do printf '#!/bin/sh\nexit 0\n' > "$U/bin/$cmd"; done
chmod +x "$U/bin/"*
sed -e "s|^PATH=.*|PATH=$U/bin:\$PATH|" -e "s|/boot|$U/boot|g" -e "s|/mnt|$U/mnt|g" \
    -e "s|-b \"\$root\"|-e \"\$root\"|" -e "s|root=/dev/mmcblk0p\([24]\) ;;|root=$U/dev/p\1 ;;|" \
    -e "s|/proc/cmdline|$U/cmdline|" -e "s|/root/.ssh|$U/root/.ssh|" -e "s|kill -HUP 1|echo tryboot > $U/restarted|" \
    -e "s|/etc/blackhand|$U/etc/blackhand|g" -e 's|sleep 2|sleep 0|' -e "s|/proc/sys/vm/drop_caches|$U/drop_caches|" \
    ../overlay/usr/bin/bh-update > "$U/bh-update"
upd() { sh "$U/bh-update" "$@" > "$U/out" 2>&1; }
runs() { echo "console=x root=/dev/mmcblk0p$1 rw" > "$U/cmdline"; }
sums() { (cd "$U/new" && find * -type f -exec md5sum {} + > "$U/SUMS"); }
send_boot() { tar -cf - -C "$U/new" . -C "$U" SUMS | upd boot; }
new_boot() { sums; send_boot; }
md5() { echo "$1" | md5sum | cut -d" " -f1; }
new_root() { echo "$1" | gzip | upd root "$(md5 "$1")" && for _ in 1 2 3 4 5; do [ -e "$U/restarted" ] && break; sleep 0.2; done; }
: > "$U/dev/p2"; : > "$U/dev/p4"
runs 2
check "update: nothing is on trial at first" '! upd trial && ! upd keep && grep -q "nothing is on trial" "$U/out"'
check "  the root filesystem alone is refused" '! new_root v2 && [ ! -s "$U/dev/p4" ]'
check "  boot files cut short are refused, the running ones untouched" \
    '! head -c 100 "$U/new/Image" | upd boot && grep -q "boot Image" "$U/boot/Image" && [ ! -e "$U/boot/tryboot.txt" ]'
check "  a root filesystem cut short never starts" \
    'new_boot && ! { echo v2 | gzip | head -c 12 | upd root "$(md5 v2)"; } && [ ! -e "$U/restarted" ] && [ ! -e "$U/boot/tryboot.txt" ]'
check "  nor does one the card kept differently" \
    'new_boot && ! { echo v1 | gzip | upd root "$(md5 v2)"; } && grep -q "did not keep" "$U/out" && [ ! -e "$U/restarted" ] && [ ! -e "$U/boot/tryboot.txt" ]'
sums; echo "worse Image" > "$U/new/Image"
check "  boot files the card kept differently are refused" '! send_boot && grep -q "did not keep" "$U/out"'
echo "new Image" > "$U/new/Image"
check "  from slot a: into b, its cmdline names partition 4, started once" \
    'new_boot && new_root v2 && [ -e "$U/restarted" ] && grep -q "new Image" "$U/boot/b/Image" && grep -q "dev/p4" "$U/boot/b/cmdline.txt" && [ "$(cat "$U/dev/p4")" = v2 ] && [ "$(cat "$U/boot/tryboot.txt")" = "$(printf "os_prefix=b/\nnew=1")" ]'
check "  config.txt still starts the old version" '[ "$(cat "$U/boot/config.txt")" = "kernel=Image" ]'
check "  the SSH key is in the new version" 'find "$U/mnt" -name authorized_keys | xargs grep -q "my key"'
runs 4
check "  on b: on trial, and no second update on top" 'upd trial && ! new_boot && grep -q "on trial" "$U/out"'
check "  kept: config.txt starts b from now on" 'upd keep && ! upd trial && grep -qx "os_prefix=b/" "$U/boot/config.txt" && [ ! -e "$U/boot/tryboot.txt" ]'
rm -f "$U/restarted"; echo "new=2" > "$U/new/config.new"
check "  from b back into a, whose config names no prefix" \
    'new_boot && new_root v3 && [ "$(cat "$U/dev/p2")" = v3 ] && [ "$(cat "$U/boot/tryboot.txt")" = "new=2" ] && grep -q "mmcblk0p2" "$U/boot/cmdline.txt" && grep -q "os_prefix=b/" "$U/boot/config.txt"'
runs 2
check "  on trial in a, then kept" 'upd trial && upd keep && [ "$(cat "$U/boot/config.txt")" = "new=2" ] && ! upd trial'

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

[ "$fail" -eq 0 ] && echo "PASS: rcS /boot fallback, /data partition, updates, post-build quote stripping"
exit "$fail"
