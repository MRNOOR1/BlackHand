#!/usr/bin/env bash
# Puts the boot files next to the kernel and makes sdcard.img.
# Args: BINARIES_DIR, then build.sh's generated dir (holds the stacked config.txt).
set -euo pipefail

BOARD_DIR="$(dirname "$0")"
BINARIES_DIR="$1"
GEN_DIR="$2"
DTB="${BINARIES_DIR}/bcm2711-rpi-cm4.dtb"   # also named in buildroot.fragment and genimage.cfg

cp "${GEN_DIR}/config.txt" "${BOARD_DIR}/cmdline.txt" "${BINARIES_DIR}/"
cp "${BINARIES_DIR}"/rpi-firmware/{start4.elf,fixup4.dat} "${BINARIES_DIR}/"
mkdir -p "${BINARIES_DIR}/overlays"
cp -r "${BINARIES_DIR}"/rpi-firmware/overlays/. "${BINARIES_DIR}/overlays/"
# Without a README here the firmware loads the overlays from /boot/overlays even
# when it starts the second slot (os_prefix=b/, see bh-update).
echo "Device tree overlays, see dtoverlay= in config.txt" > "${BINARIES_DIR}/overlays/README"

# The firmware ignores every dtoverlay= line unless the base DTB has
# __symbols__, and the Pi kernel build drops Buildroot's -@ flag. Rebuild it.
DTC="$(dirname "${BINARIES_DIR}")/host/bin/linux-dtc"
"${DTC}" -I dtb -O dts "${DTB}" 2>/dev/null | "${DTC}" -@ -I dts -O dtb -o "${DTB}.tmp" - 2>/dev/null
mv "${DTB}.tmp" "${DTB}"
# Consume the full dtc stream (avoid grep -q / early exit SIGPIPE under pipefail)
# and verify __symbols__ contains real label mappings, not an empty node.
"${DTC}" -I dtb -O dts "${DTB}" 2>/dev/null | awk '
    /__symbols__[[:space:]]*\{/ { in_sym = 1; next }
    in_sym && /\};/ { in_sym = 0 }
    in_sym && /=[[:space:]]*"\// { found = 1 }
    END { exit(found ? 0 : 1) }
' || { echo "post-image: ${DTB} has no __symbols__ mappings" >&2; exit 1; }

support/scripts/genimage.sh -c "${BOARD_DIR}/genimage.cfg"
# rcS puts the second slot at 512 MiB and /data at 1 GiB, past the image, so a
# reflash keeps /data.
[ "$(stat -c %s "${BINARIES_DIR}/sdcard.img")" -le $((1048576 * 512)) ] ||
    { echo "post-image: sdcard.img passes 512 MiB, where the second slot starts" >&2; exit 1; }
