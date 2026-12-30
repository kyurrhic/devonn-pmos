#!/usr/bin/env bash
# Reproducibly extract proprietary firmware, vendor kernel modules (367 .ko),
# device tree blob (mt6855-motorola-devonn.dtb), and vbmeta.img from a stock
# Motorola Moto G Power 5G 2023 (devonn) CFC firmware zip.
#
# Usage:
#   ./scripts/extract-stock-blobs.sh /path/to/DEVONN_G_SYS_..._CFC.xml.zip
#
# Requirements: unzip, python3, lz4, cpio, simg2img (android-sdk-libsparse-utils),
#               and either fsck.erofs (erofs-utils) OR sudo mount -t erofs.

set -euo pipefail

if [ $# -lt 1 ]; then
    echo "Usage: $0 <stock-firmware-CFC.xml.zip>" >&2
    exit 1
fi

ZIP_PATH="$(realpath "$1")"
REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK_DIR="$REPO_ROOT/build/extract-work"

for tool in unzip python3 lz4 cpio simg2img tar; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "ERROR: Required tool '$tool' not found in PATH." >&2
        exit 1
    fi
done

mkdir -p "$WORK_DIR" "$REPO_ROOT/stock-fw-boot"
echo "==> [1/5] Unzipping vendor_boot.img, vbmeta.img, and super sparsechunks from $(basename "$ZIP_PATH")"
unzip -o -j "$ZIP_PATH" \
    'vbmeta.img' 'vendor_boot.img' 'boot.img' 'dtbo.img' 'super.img_sparsechunk.*' \
    -d "$WORK_DIR/zip"

cp -f "$WORK_DIR/zip/vbmeta.img" "$REPO_ROOT/stock-fw-boot/vbmeta.img"
cp -f "$WORK_DIR/zip/vendor_boot.img" "$REPO_ROOT/stock-fw-boot/vendor_boot.img"
cp -f "$WORK_DIR/zip/boot.img" "$REPO_ROOT/stock-fw-boot/boot.img"
[ -f "$WORK_DIR/zip/dtbo.img" ] && cp -f "$WORK_DIR/zip/dtbo.img" "$REPO_ROOT/stock-fw-boot/dtbo.img"

echo "==> [2/5] Unpacking Android Boot Header v4 vendor_boot.img (ramdisk + DTB)"
python3 - "$WORK_DIR/zip/vendor_boot.img" "$WORK_DIR/vboot" << 'PYEOF'
import os, struct, sys

vboot_path, out_dir = sys.argv[1], sys.argv[2]
os.makedirs(out_dir, exist_ok=True)
with open(vboot_path, "rb") as f:
    data = f.read()

magic = data[:8]
assert magic == b"VNDRBOOT", f"Unexpected magic: {magic!r}"
hdr_ver, page_sz, k_addr, r_addr, ramdisk_sz = struct.unpack_from("<5I", data, 8)
assert hdr_ver == 4, f"Expected vendor_boot header v4, got v{hdr_ver}"
# v4 layout: dtb_size at offset 2100 (8+20+2048+4+16+4 = 2100)
dtb_sz, dtb_addr = struct.unpack_from("<IQ", data, 2100)

def align(n, p):
    return ((n + p - 1) // p) * p

hdr_pages = align(2128, page_sz)
ramdisk_off = hdr_pages
dtb_off = ramdisk_off + align(ramdisk_sz, page_sz)

with open(os.path.join(out_dir, "vendor_ramdisk"), "wb") as f:
    f.write(data[ramdisk_off : ramdisk_off + ramdisk_sz])
with open(os.path.join(out_dir, "mt6855-motorola-devonn.dtb"), "wb") as f:
    f.write(data[dtb_off : dtb_off + dtb_sz])
print(f"Unpacked vendor_boot v{hdr_ver}: ramdisk={ramdisk_sz}B, dtb={dtb_sz}B")
PYEOF

cp -f "$WORK_DIR/vboot/mt6855-motorola-devonn.dtb" \
    "$REPO_ROOT/pmaports/linux-motorola-devonn/mt6855-motorola-devonn.dtb"

rm -rf "$WORK_DIR/vram_fs"
mkdir -p "$WORK_DIR/vram_fs"
(
    cd "$WORK_DIR/vram_fs"
    if lz4 -t "$WORK_DIR/vboot/vendor_ramdisk" >/dev/null 2>&1; then
        lz4 -dc "$WORK_DIR/vboot/vendor_ramdisk" | cpio -idmu --quiet
    else
        gzip -dc "$WORK_DIR/vboot/vendor_ramdisk" | cpio -idmu --quiet
    fi
)

echo "==> [3/5] Reassembling super.raw and extracting vendor_a.img & vendor_dlkm_a.img"
# Sort sparsechunks numerically (super.img_sparsechunk.0, .1, ..., .15)
mapfile -t CHUNKS < <(ls -1 "$WORK_DIR/zip"/super.img_sparsechunk.* | sort -V)
simg2img "${CHUNKS[@]}" "$WORK_DIR/super.raw"

python3 - "$WORK_DIR/super.raw" "$WORK_DIR" << 'PYEOF'
import os, struct, sys

super_path, out_dir = sys.argv[1], sys.argv[2]
with open(super_path, "rb") as f:
    f.seek(4096)
    magic, = struct.unpack("<I", f.read(4))
    assert magic == 0x616C4467, f"Invalid LP geometry magic: 0x{magic:08x}"
    hdr_off = 4096 + 8192
    f.seek(hdr_off)
    hdr = f.read(256)
    hm, _maj, _min, hsz, _hc, tsz, _tc = struct.unpack("<IHHI32sI32s", hdr[:80])
    assert hm == 0x414C5030, f"Invalid LP header magic: 0x{hm:08x}"
    descs = [struct.unpack("<III", hdr[80 + i * 12 : 80 + (i + 1) * 12]) for i in range(4)]
    f.seek(hdr_off + hsz)
    tables = f.read(tsz)

    p_off, p_num, p_esz = descs[0]
    e_off, e_num, e_esz = descs[1]
    extents = [struct.unpack("<QIQI", tables[e_off + i * e_esz : e_off + i * e_esz + 24]) for i in range(e_num)]

    for i in range(p_num):
        name_b, _attrs, first_ext, num_ext, _grp = struct.unpack("<36sIIII", tables[p_off + i * p_esz : p_off + i * p_esz + 52])
        name = name_b.split(b"\x00", 1)[0].decode("ascii", "replace")
        if name not in ("vendor_a", "vendor_dlkm_a"):
            continue
        out_img = os.path.join(out_dir, f"{name}.img")
        print(f"Extracting {name} ({num_ext} extent(s)) -> {out_img}")
        with open(out_img, "wb") as out:
            for num_sec, ttype, tdata, _src in extents[first_ext : first_ext + num_ext]:
                if ttype != 0 or num_sec == 0:
                    continue
                f.seek(tdata * 512)
                rem = num_sec * 512
                while rem > 0:
                    buf = f.read(min(rem, 4 * 1024 * 1024))
                    if not buf:
                        break
                    out.write(buf)
                    rem -= len(buf)
PYEOF

echo "==> [4/5] Extracting /vendor/firmware and vendor_dlkm .ko modules"
rm -rf "$WORK_DIR/vendor_fs" "$WORK_DIR/dlkm_fs" "$WORK_DIR/staged_modules"
mkdir -p "$WORK_DIR/vendor_fs" "$WORK_DIR/dlkm_fs" "$WORK_DIR/staged_modules"

if command -v fsck.erofs >/dev/null 2>&1; then
    fsck.erofs --extract="$WORK_DIR/vendor_fs" "$WORK_DIR/vendor_a.img" >/dev/null
    fsck.erofs --extract="$WORK_DIR/dlkm_fs" "$WORK_DIR/vendor_dlkm_a.img" >/dev/null
else
    echo "    (fsck.erofs not found; using sudo mount -o ro,loop -t erofs)"
    mkdir -p "$WORK_DIR/mnt_vendor" "$WORK_DIR/mnt_dlkm"
    sudo mount -o ro,loop -t erofs "$WORK_DIR/vendor_a.img" "$WORK_DIR/mnt_vendor"
    sudo mount -o ro,loop -t erofs "$WORK_DIR/vendor_dlkm_a.img" "$WORK_DIR/mnt_dlkm"
    trap 'sudo umount "$WORK_DIR/mnt_vendor" "$WORK_DIR/mnt_dlkm" 2>/dev/null || true' EXIT
    cp -a "$WORK_DIR/mnt_vendor/firmware" "$WORK_DIR/vendor_fs/firmware"
    cp -a "$WORK_DIR/mnt_dlkm/lib" "$WORK_DIR/dlkm_fs/lib"
    sudo umount "$WORK_DIR/mnt_vendor" "$WORK_DIR/mnt_dlkm"
    trap - EXIT
fi

echo "==> [5/5] Packaging devonn-firmware.tar.gz and devonn-vendor-modules.tar.gz"
tar -czf "$REPO_ROOT/pmaports/firmware-motorola-devonn/devonn-firmware.tar.gz" \
    -C "$WORK_DIR/vendor_fs" firmware

find "$WORK_DIR/vram_fs/lib/modules" -name '*.ko' -exec cp -f {} "$WORK_DIR/staged_modules/" \;
find "$WORK_DIR/dlkm_fs/lib/modules" -name '*.ko' -exec cp -f {} "$WORK_DIR/staged_modules/" \;

KO_COUNT="$(find "$WORK_DIR/staged_modules" -maxdepth 1 -name '*.ko' | wc -l)"
tar -czf "$REPO_ROOT/pmaports/linux-motorola-devonn/devonn-vendor-modules.tar.gz" \
    -C "$WORK_DIR/staged_modules" .

echo "==> Done!"
echo "    Firmware : pmaports/firmware-motorola-devonn/devonn-firmware.tar.gz"
echo "    Modules  : pmaports/linux-motorola-devonn/devonn-vendor-modules.tar.gz ($KO_COUNT .ko files)"
echo "    DTB      : pmaports/linux-motorola-devonn/mt6855-motorola-devonn.dtb"
echo "    vbmeta   : stock-fw-boot/vbmeta.img"
echo "    Next     : run ./scripts/build-kernel.sh"
