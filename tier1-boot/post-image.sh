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

# The firmware ignores every dtoverlay= line unless the base DTB has
# __symbols__, and the Pi kernel build drops Buildroot's -@ flag. Rebuild it.
DTC="$(dirname "${BINARIES_DIR}")/host/bin/linux-dtc"
"${DTC}" -I dtb -O dts "${DTB}" 2>/dev/null | "${DTC}" -@ -I dts -O dtb -o "${DTB}.tmp" - 2>/dev/null
mv "${DTB}.tmp" "${DTB}"
# Not grep -q: it stops reading at the first match, dtc then dies on the
# closed pipe and pipefail fails the build (about 1 build in 7).
"${DTC}" -I dtb -O dts "${DTB}" 2>/dev/null | grep __symbols__ > /dev/null \
    || { echo "post-image: ${DTB} has no __symbols__" >&2; exit 1; }

support/scripts/genimage.sh -c "${BOARD_DIR}/genimage.cfg"
