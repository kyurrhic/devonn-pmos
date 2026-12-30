#!/usr/bin/env bash
# Sync pmaports/ into pmbootstrap, build firmware/kernel/device packages,
# generate KDE Plasma Mobile rootfs + boot images, and export to /tmp/postmarketOS-export/.
#
# Usage:
#   ./scripts/build-images.sh              # Build with LUKS2 FDE (default passphrase: 147147)
#   ./scripts/build-images.sh --no-fde     # Build without Full Disk Encryption
#   FDE_PASS=123456 USER_PASS=123456 ./scripts/build-images.sh

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PMAPORTS_DIR="${PMAPORTS_DIR:-$HOME/.local/var/pmbootstrap/cache_git/pmaports}"
USE_FDE=1
FDE_PASS="${FDE_PASS:-147147}"
USER_PASS="${USER_PASS:-147147}"

for arg in "$@"; do
    case "$arg" in
        --no-fde) USE_FDE=0 ;;
        --fde)    USE_FDE=1 ;;
        -h|--help)
            echo "Usage: $0 [--fde | --no-fde]"
            exit 0
            ;;
        *)
            echo "Unknown argument: $arg" >&2
            exit 2
            ;;
    esac
done

for req in \
    "$REPO_ROOT/pmaports/firmware-motorola-devonn/devonn-firmware.tar.gz" \
    "$REPO_ROOT/pmaports/linux-motorola-devonn/vmlinuz-devonn" \
    "$REPO_ROOT/pmaports/linux-motorola-devonn/mt6855-motorola-devonn.dtb" \
    "$REPO_ROOT/pmaports/linux-motorola-devonn/devonn-vendor-modules.tar.gz"; do
    if [ ! -f "$req" ]; then
        echo "ERROR: Missing generated artifact: $req" >&2
        echo "Run ./scripts/extract-stock-blobs.sh and ./scripts/build-kernel.sh first." >&2
        exit 1
    fi
done

if [ ! -d "$PMAPORTS_DIR/device/downstream" ]; then
    echo "ERROR: pmbootstrap pmaports directory not found at $PMAPORTS_DIR" >&2
    echo "Run 'pmbootstrap init' first (channel=systemd-edge, vendor=motorola, codename=devonn, ui=plasma-mobile)." >&2
    exit 1
fi

echo "==> [1/4] Syncing pmaports packages into $PMAPORTS_DIR/device/downstream/"
for pkg in firmware-motorola-devonn linux-motorola-devonn device-motorola-devonn; do
    mkdir -p "$PMAPORTS_DIR/device/downstream/$pkg"
    rsync -a --delete "$REPO_ROOT/pmaports/$pkg/" "$PMAPORTS_DIR/device/downstream/$pkg/"
done

echo "==> [2/4] Updating checksums and building packages"
pmbootstrap checksum firmware-motorola-devonn linux-motorola-devonn device-motorola-devonn
pmbootstrap -y --no-cross build --force firmware-motorola-devonn linux-motorola-devonn device-motorola-devonn

echo "==> [3/4] Installing KDE Plasma Mobile rootfs (FDE=$USE_FDE)"
pmbootstrap -y zap -r
if [ "$USE_FDE" -eq 1 ]; then
    PMB_FDE_PASSWORD="$FDE_PASS" pmbootstrap -y --no-cross install \
        --fde --password "$USER_PASS" --filesystem ext4
else
    pmbootstrap -y --no-cross install \
        --password "$USER_PASS" --filesystem ext4
fi

echo "==> [4/4] Exporting boot.img, vendor_boot.img, and motorola-devonn.img"
pmbootstrap export
ls -lLh /tmp/postmarketOS-export/boot.img \
        /tmp/postmarketOS-export/vendor_boot.img \
        /tmp/postmarketOS-export/motorola-devonn.img

echo "==> Build complete! Exported to /tmp/postmarketOS-export/"
echo "    To flash to slot_a (preserving TWRP on slot_b): ./scripts/flash.sh"
