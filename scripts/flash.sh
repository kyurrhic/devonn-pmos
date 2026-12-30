#!/usr/bin/env bash
# Interactive safety-checked fastboot flasher for Motorola Moto G Power 5G 2023 (devonn).
# Flashes vbmeta_a, boot_a, vendor_boot_a, and userdata on slot_a while preserving
# TWRP recovery on slot_b.
#
# Usage:
#   ./scripts/flash.sh [export_dir] [vbmeta_img]

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
EXPORT_DIR="${1:-/tmp/postmarketOS-export}"
VBMETA_IMG="${2:-$REPO_ROOT/stock-fw-boot/vbmeta.img}"

BOOT_IMG="$EXPORT_DIR/boot.img"
VBOOT_IMG="$EXPORT_DIR/vendor_boot.img"
ROOTFS_IMG="$EXPORT_DIR/motorola-devonn.img"

for f in "$VBMETA_IMG" "$BOOT_IMG" "$VBOOT_IMG" "$ROOTFS_IMG"; do
    if [ ! -f "$f" ]; then
        echo "ERROR: Required image not found: $f" >&2
        exit 1
    fi
done

if ! command -v fastboot >/dev/null 2>&1; then
    echo "ERROR: fastboot not found in PATH." >&2
    exit 1
fi

DEVICES="$(fastboot devices)"
if [ -z "$DEVICES" ]; then
    echo "ERROR: No fastboot device detected. Boot the phone into fastboot (Vol Down + Power)." >&2
    exit 1
fi

echo "Detected fastboot device:"
echo "$DEVICES"
echo ""
echo "Images to flash to slot_a (userdata WILL BE WIPED; slot_b is preserved):"
ls -lLh "$VBMETA_IMG" "$BOOT_IMG" "$VBOOT_IMG" "$ROOTFS_IMG"
echo ""
read -r -p "Type FLASH to continue, or anything else to abort: " CONFIRM
if [ "$CONFIRM" != "FLASH" ]; then
    echo "Aborted."
    exit 1
fi

fastboot set_active a
fastboot --disable-verity --disable-verification flash vbmeta_a "$VBMETA_IMG"
fastboot flash boot_a "$BOOT_IMG"
fastboot flash vendor_boot_a "$VBOOT_IMG"
fastboot flash userdata "$ROOTFS_IMG"

echo ""
echo "==> Flash complete! Run 'fastboot reboot' (or press Power on Start) to boot Nura."
