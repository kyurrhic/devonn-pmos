#!/usr/bin/env bash
# Reproducibly build the KMI-exact AOSP GKI 5.10.218 kernel for motorola-devonn
# using AOSP Clang r416183b, verify 0 KMI CRC mismatches against all 367 vendor
# .ko modules, and stage outputs into pmaports/linux-motorola-devonn/.
#
# Usage:
#   ./scripts/build-kernel.sh

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
GKI_COMMIT="124993efd06e"
GKI_URL="https://android.googlesource.com/kernel/common/+archive/${GKI_COMMIT}.tar.gz"
CLANG_TAG="clang-r416183b"
CLANG_URL="https://android.googlesource.com/platform/prebuilts/clang/host/linux-x86/+archive/refs/heads/android12-release/${CLANG_TAG}.tar.gz"

SRC_DIR="$REPO_ROOT/src/gki-${GKI_COMMIT}"
CLANG_DIR="$REPO_ROOT/toolchain/${CLANG_TAG}"
OUT_DIR="$REPO_ROOT/build/gki-out"
LINUX_PKG="$REPO_ROOT/pmaports/linux-motorola-devonn"

mkdir -p "$REPO_ROOT/src" "$REPO_ROOT/toolchain" "$OUT_DIR"

if [ ! -d "$CLANG_DIR/bin" ]; then
    echo "==> Downloading AOSP ${CLANG_TAG} toolchain..."
    mkdir -p "$CLANG_DIR"
    curl -fL "$CLANG_URL" -o "$REPO_ROOT/toolchain/${CLANG_TAG}.tar.gz"
    tar -xzf "$REPO_ROOT/toolchain/${CLANG_TAG}.tar.gz" -C "$CLANG_DIR"
fi

if [ ! -f "$SRC_DIR/Makefile" ]; then
    echo "==> Downloading AOSP GKI 5.10.218 (${GKI_COMMIT}) kernel source..."
    mkdir -p "$SRC_DIR"
    curl -fL "$GKI_URL" -o "$REPO_ROOT/src/common-${GKI_COMMIT}.tar.gz"
    tar -xzf "$REPO_ROOT/src/common-${GKI_COMMIT}.tar.gz" -C "$SRC_DIR"
fi

export PATH="$CLANG_DIR/bin:$PATH"
MAKE_ARGS=(
    -C "$SRC_DIR"
    O="$OUT_DIR"
    ARCH=arm64
    CC=clang
    LD=ld.lld
    AR=llvm-ar
    NM=llvm-nm
    OBJCOPY=llvm-objcopy
    OBJDUMP=llvm-objdump
    STRIP=llvm-strip
    LLVM=1
    LLVM_IAS=1
    CROSS_COMPILE=aarch64-linux-gnu-
    CROSS_COMPILE_COMPAT=arm-linux-gnueabi-
    -j"$(nproc)"
)

echo "==> Configuring kernel from pmaports/linux-motorola-devonn/config-motorola-devonn.aarch64"
cp -f "$LINUX_PKG/config-motorola-devonn.aarch64" "$OUT_DIR/.config"
make "${MAKE_ARGS[@]}" olddefconfig

echo "==> Building Image.gz and Module.symvers (5.10.218-android12-9-nura)"
make "${MAKE_ARGS[@]}" Image.gz modules

if [ -f "$LINUX_PKG/devonn-vendor-modules.tar.gz" ]; then
    echo "==> Verifying KMI symbol CRCs against all vendor .ko modules"
    TMP_MODS="$(mktemp -d)"
    trap 'rm -rf "$TMP_MODS"' EXIT
    tar -xzf "$LINUX_PKG/devonn-vendor-modules.tar.gz" -C "$TMP_MODS"
    python3 "$REPO_ROOT/scripts/check_kmi_crcs.py" "$OUT_DIR/Module.symvers" "$TMP_MODS"
    rm -rf "$TMP_MODS"
    trap - EXIT
else
    echo "WARN: $LINUX_PKG/devonn-vendor-modules.tar.gz not found; skipping KMI CRC check."
    echo "      Run ./scripts/extract-stock-blobs.sh first to extract vendor modules."
fi

echo "==> Staging kernel outputs into pmaports/linux-motorola-devonn/"
cp -f "$OUT_DIR/arch/arm64/boot/Image.gz" "$LINUX_PKG/vmlinuz-devonn"
cp -f "$OUT_DIR/include/config/kernel.release" "$LINUX_PKG/kernel.release"
cp -f "$OUT_DIR/modules.builtin" "$LINUX_PKG/modules.builtin"
cp -f "$OUT_DIR/modules.builtin.modinfo" "$LINUX_PKG/modules.builtin.modinfo"

echo "==> Done! Built $(cat "$LINUX_PKG/kernel.release") ($(du -h "$LINUX_PKG/vmlinuz-devonn" | cut -f1))"
echo "    Next: run ./scripts/build-images.sh"
