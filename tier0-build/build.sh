#!/usr/bin/env bash
# Build an image containing tiers 0..TIER. Runs inside the build container
# (see the root Makefile); never on the host.
#
#   build.sh TIER
#
# Each tier may provide any of these; build.sh stacks them in tier order:
#   buildroot.fragment   Buildroot options  -> appended to the defconfig
#   linux.fragment       kernel options     -> BR2_LINUX_KERNEL_CONFIG_FRAGMENT_FILES
#   overlay/             rootfs files       -> BR2_ROOTFS_OVERLAY
#   post-build.sh        rootfs fix-ups     -> BR2_ROOTFS_POST_BUILD_SCRIPT
#   services.conf        supervised daemons -> /etc/blackhand/services.conf
#   config.txt           boot config lines  -> /boot/config.txt
set -euo pipefail

TIER="${1:?usage: build.sh TIER}"
case "$TIER" in [0-9]) ;; *) echo "build.sh: TIER must be 0-9" >&2; exit 2 ;; esac

BUILDROOT_TAG=2024.02.13
REPO=/work/blackhand
CACHE=/work/cache
BR="$CACHE/buildroot-$BUILDROOT_TAG"
OUT="$CACHE/output-tier$TIER"
GEN="$OUT/blackhand"

if [ ! -d "$BR" ]; then
    git clone --depth 1 --branch "$BUILDROOT_TAG" \
        https://github.com/buildroot/buildroot.git "$BR"
fi

TIERS=()
for t in $(seq 0 "$TIER"); do
    d=$(echo "$REPO"/tier"$t"-*)
    [ -d "$d" ] || { echo "build.sh: no folder for tier $t" >&2; exit 1; }
    TIERS+=("$d")
done

rm -rf "$GEN"
mkdir -p "$GEN/overlay/etc/blackhand"

overlays="" posts="" kfrags=""
: > "$GEN/defconfig"
: > "$GEN/overlay/etc/blackhand/services.conf"
: > "$GEN/config.base"
: > "$GEN/config.overlays"
for d in "${TIERS[@]}"; do
    if [ -f "$d/buildroot.fragment" ]; then
        cat "$d/buildroot.fragment" >> "$GEN/defconfig"
        printf '\n' >> "$GEN/defconfig"
    fi
    [ -f "$d/linux.fragment" ] && kfrags="$kfrags $d/linux.fragment"
    [ -d "$d/overlay" ]        && overlays="$overlays $d/overlay"
    [ -f "$d/post-build.sh" ]  && posts="$posts $d/post-build.sh"
    if [ -f "$d/services.conf" ]; then
        cat "$d/services.conf" >> "$GEN/overlay/etc/blackhand/services.conf"
        printf '\n' >> "$GEN/overlay/etc/blackhand/services.conf"
    fi
    if [ -f "$d/config.txt" ]; then
        while IFS= read -r line || [ -n "$line" ]; do
            trimmed="${line#"${line%%[![:space:]]*}"}"
            case "$trimmed" in
                dtoverlay=*) printf '%s\n' "$line" >> "$GEN/config.overlays" ;;
                *)           printf '%s\n' "$line" >> "$GEN/config.base" ;;
            esac
        done < "$d/config.txt"
        printf '\n' >> "$GEN/config.base"
    fi
done
cat "$GEN/config.base" "$GEN/config.overlays" > "$GEN/config.txt"
rm -f "$GEN/config.base" "$GEN/config.overlays"

commit=$(git -c safe.directory='*' -C "$REPO" describe --always --dirty 2>/dev/null || echo unknown)
printf 'tier=%s\ncommit=%s\nbuilt=%s\n' "$TIER" "$commit" "$(date -u +%Y-%m-%dT%H:%M:%SZ)" \
    > "$GEN/overlay/etc/blackhand/build-id"

# Tier 1 makes the bootable image; below it there is only a root filesystem.
post_image=""
[ "$TIER" -ge 1 ] && post_image="$REPO/tier1-boot/post-image.sh"

cat >> "$GEN/defconfig" <<EOF
BR2_DL_DIR="$CACHE/dl"
BR2_CCACHE=y
BR2_CCACHE_DIR="$CACHE/ccache"
BR2_LINUX_KERNEL_CONFIG_FRAGMENT_FILES="${kfrags# }"
BR2_ROOTFS_OVERLAY="${overlays# } $GEN/overlay"
BR2_ROOTFS_POST_BUILD_SCRIPT="${posts# }"
BR2_ROOTFS_POST_IMAGE_SCRIPT="$post_image"
BR2_ROOTFS_POST_SCRIPT_ARGS="$GEN"
EOF

make -C "$BR" O="$OUT" BR2_EXTERNAL="$REPO" BR2_DEFCONFIG="$GEN/defconfig" defconfig

# Kconfig silently drops options it does not know or cannot satisfy. Fail
# instead, so a fragment never claims something the image does not have.
missing=0
for d in "${TIERS[@]}"; do
    [ -f "$d/buildroot.fragment" ] || continue
    while IFS= read -r line || [ -n "$line" ]; do
        case "$line" in
            BR2_*=*|"# BR2_"*" is not set") ;;
            *) continue ;;
        esac
        grep -qxF "$line" "$OUT/.config" || { echo "build.sh: dropped by Kconfig: $line" >&2; missing=1; }
    done < "$d/buildroot.fragment"
done
[ "$missing" -eq 0 ] || exit 1

# Buildroot never deletes from target/, so a file removed from an overlay or
# a package dropped from a fragment would stay in the image. Start target/
# empty every build: packages are reinstalled, not recompiled.
# host-gcc-final also installs the toolchain's runtime libraries there.
rm -rf "$OUT/target"
find "$OUT/build" -name .stamp_target_installed -delete 2>/dev/null || true
rm -f "$OUT"/build/host-gcc-final-*/.stamp_host_installed
# Our own packages are always rebuilt from the tree (seconds): Buildroot
# never rebuilds a local package when its source changed.
rm -rf "$OUT"/build/blackhand-*

# Nor does it rebuild any other package when only its options changed. Start
# over each one whose options differ from the last finished build's.
grep BR2_PACKAGE_ "$OUT/.config" | sort > "$GEN/packages"
touch "$OUT/blackhand-packages.stamp"
changed=$(comm -3 "$OUT/blackhand-packages.stamp" "$GEN/packages")
for p in $(make -s --no-print-directory -C "$BR" O="$OUT" show-targets); do
    name=${p^^}
    if grep -q "BR2_PACKAGE_${name//-/_}[_= ]" <<< "$changed"; then
        echo ">>> options changed: rebuilding $p"
        make -C "$BR" O="$OUT" "$p-dirclean"
    fi
done

# Buildroot does not track changes to kernel config fragments, kernel source
# options, or embedded panel init blobs; force a kernel reconfigure/rebuild
# whenever any of them change.
kstamp=""
if [ -n "$kfrags" ]; then
    kstamp=$(
        {
            for d in "${TIERS[@]}"; do
                if [ -f "$d/linux.fragment" ]; then
                    printf '=== %s/linux.fragment ===\n' "$d"
                    cat "$d/linux.fragment"
                    printf '\n'
                fi
                if [ -f "$d/buildroot.fragment" ]; then
                    printf '=== %s/buildroot.fragment:kernel ===\n' "$d"
                    grep -E '^(# )?BR2_LINUX_KERNEL_' "$d/buildroot.fragment" || true
                fi
            done
            if [ "$TIER" -ge 2 ]; then
                for f in "$REPO"/tier2-display/blackhand-panel/panel*.txt; do
                    [ -f "$f" ] || continue
                    printf '=== %s ===\n' "$f"
                    cat "$f"
                    printf '\n'
                done
            fi
        } | sha256sum | awk '{print $1}'
    )
    old_kstamp=$(cat "$OUT/blackhand-kernel.stamp" 2>/dev/null || true)
    if [ "$kstamp" != "$old_kstamp" ]; then
        for kdir in "$OUT"/build/linux-*; do
            case "$kdir" in "$OUT/build/linux-headers-"*) continue ;; esac
            [ -d "$kdir" ] || continue
            rm -f "$kdir/.stamp_configured" "$kdir/.stamp_built"
        done
    fi
fi

make -C "$BR" O="$OUT"
cp "$GEN/packages" "$OUT/blackhand-packages.stamp"

if [ -n "$kfrags" ]; then
    kconfig=""
    for kdir in "$OUT"/build/linux-*; do
        case "$kdir" in "$OUT/build/linux-headers-"*) continue ;; esac
        [ -f "$kdir/.config" ] || continue
        if [ -z "$kconfig" ] || [ "$kdir/.config" -nt "$kconfig" ]; then
            kconfig="$kdir/.config"
        fi
    done
    [ -n "$kconfig" ] || { echo "build.sh: kernel .config not found under $OUT/build/linux-*" >&2; exit 1; }
    missing=0
    for d in "${TIERS[@]}"; do
        [ -f "$d/linux.fragment" ] || continue
        while IFS= read -r line || [ -n "$line" ]; do
            case "$line" in
                CONFIG_*=*|"# CONFIG_"*" is not set") ;;
                *) continue ;;
            esac
            grep -qxF "$line" "$kconfig" || { echo "build.sh: dropped by kernel Kconfig: $line" >&2; missing=1; }
        done < "$d/linux.fragment"
    done
    [ "$missing" -eq 0 ] || exit 1
    printf '%s\n' "$kstamp" > "$OUT/blackhand-kernel.stamp"
fi

mkdir -p "$REPO/output"
if [ "$TIER" -ge 1 ]; then
    rm -f "$REPO/output/tier$TIER-sdcard.img"
    (umask 077 && cp "$OUT/images/sdcard.img" "$REPO/output/tier$TIER-sdcard.img")
    chmod 600 "$REPO/output/tier$TIER-sdcard.img"
    echo ">>> output/tier$TIER-sdcard.img"
else
    cp "$OUT/images/rootfs.ext4" "$REPO/output/tier0-rootfs.ext4"
    echo ">>> output/tier0-rootfs.ext4"
fi
