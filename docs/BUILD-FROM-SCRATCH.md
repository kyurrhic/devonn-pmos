# Building Nura (postmarketOS) for `motorola-devonn` from Scratch

This guide reproduces the complete **Nura (postmarketOS) + KDE Plasma Mobile** build for the **Motorola Moto G Power 5G (2023)** (`devonn` / `XT2311-4`, MediaTek Dimensity 930 / `MT6855`) starting from a clean Linux host and a stock Motorola firmware package.

---

## 1. Prerequisites

### Hardware & Phone State
- **Device**: Motorola Moto G Power 5G 2023 (`devonn`, tested on SKU `XT2311-4`, 4 GB RAM / 128 GB UFS).
- **Unlocked Bootloader**: Bootloader unlocked via Motorola's official unlock process.
- **Stock Android 14 Base Firmware**: Tested on `U1TOS34.1-157-5-25` (`DEVONN_G_SYS_U1TOS34.1_157_5_25_subsidy_SPECTRUM_regulatory_DEFAULT_cid50_CFC.xml.zip`).
  - Keeping stock Android's `super` partition (`system_a`, `vendor_a`) intact is **required** for `devonn-gpsd` (which mounts `system_a` & `vendor_a` read-only at runtime to execute `/vendor/bin/mnld`).
- **Recommended Recovery**: Install TWRP onto **`slot_b`** before flashing Nura onto **`slot_a`** so you always have an unbreakable local recovery slot.

### Host PC Packages (Ubuntu / Debian)
```bash
sudo apt update
sudo apt install -y \
    git curl unzip python3 python3-pip rsync lz4 cpio kmod bc bison flex \
    libssl-dev libelf-dev dwarves android-sdk-libsparse-utils erofs-utils \
    android-tools-fastboot android-tools-adb gcc-aarch64-linux-gnu \
    gcc-arm-linux-gnueabi qemu-user-static
```

### Install `pmbootstrap` (Nura / postmarketOS)
```bash
git clone https://gitlab.nura.eco/nura/pmbootstrap.git
pipx install ./pmbootstrap   # or install in a virtualenv
pmbootstrap --version        # tested with 3.13.1
```

---

## 2. Extract Proprietary Firmware, Vendor Modules & DTB

Because MediaTek/Motorola firmware blobs and prebuilt vendor `.ko` modules cannot be redistributed in this repository, extract them directly from your stock Motorola CFC firmware zip:

```bash
./scripts/extract-stock-blobs.sh /path/to/DEVONN_G_SYS_U1TOS34.1_157_5_25_subsidy_SPECTRUM_regulatory_DEFAULT_cid50_CFC.xml.zip
```

This script automatically performs five steps:
1. Unzips `vbmeta.img`, `vendor_boot.img`, `boot.img`, `dtbo.img`, and `super.img_sparsechunk.*`.
2. Parses the Android Boot Image Header v4 `vendor_boot.img` to extract `mt6855-motorola-devonn.dtb` and unpacks the first-stage `vendor_ramdisk` `.ko` modules.
3. Reassembles `super.raw` via `simg2img` and parses Android LP dynamic partition metadata to extract `vendor_a.img` and `vendor_dlkm_a.img`.
4. Extracts `/vendor/firmware/*` (161 blobs: ConnSys `soc2_2` patches, `WMT_SOC.cfg`, Chipone `ICNL9922.bin`, SCP/ADSP/PowerVR firmware) and `/lib/modules/*.ko` (using `fsck.erofs` or read-only `mount -t erofs`).
5. Produces:
   - `pmaports/firmware-motorola-devonn/devonn-firmware.tar.gz`
   - `pmaports/linux-motorola-devonn/devonn-vendor-modules.tar.gz` (367 `.ko` modules)
   - `pmaports/linux-motorola-devonn/mt6855-motorola-devonn.dtb`
   - `stock-fw-boot/vbmeta.img`

---

## 3. Build the KMI-Exact AOSP GKI `5.10.218` Kernel

MediaTek's 367 vendor `.ko` modules require strict Android 12 GKI 5.10 KMI ABI compatibility (`CONFIG_MODVERSIONS=y`, `CONFIG_CFI_CLANG=y`, `CONFIG_SHADOW_CALL_STACK=y`).

```bash
./scripts/build-kernel.sh
```

What `build-kernel.sh` does:
1. Downloads AOSP Clang `r416183b` and AOSP `kernel/common` commit `124993efd06e` (`5.10.218-android12-9`).
2. Applies `pmaports/linux-motorola-devonn/config-motorola-devonn.aarch64` (stock GKI defconfig + the 16-option Nura/systemd fragment in [kernel/devonn-nura.fragment](../kernel/devonn-nura.fragment)).
3. Compiles `Image.gz` and `Module.symvers` using ThinLTO (`LLVM=1 LLVM_IAS=1`).
4. Runs [scripts/check_kmi_crcs.py](../scripts/check_kmi_crcs.py) across all 367 vendor `.ko` modules and verifies:
   ```text
   Checked 367 .ko modules.
   CRC MISMATCHES against vmlinux: 0
   SUCCESS: Zero CRC mismatches against vmlinux!
   ```
5. Stages `vmlinuz-devonn`, `kernel.release`, `modules.builtin`, and `modules.builtin.modinfo` into `pmaports/linux-motorola-devonn/`.

---

## 4. Initialize `pmbootstrap` & Build Packages / Images

### 4.1 First-Time `pmbootstrap init`
Run `pmbootstrap init` once and choose:
- **Channel**: `systemd-edge`
- **Vendor**: `motorola`
- **Device codename**: `devonn` (after first syncing `pmaports/` or selecting `motorola`/`devonn` once synced)
- **User interface**: `plasma-mobile`
- **Systemd**: `yes` (default for Plasma Mobile)
- **Username**: `user`

*(Tip: if `motorola-devonn` isn't listed yet during `pmbootstrap init`, run `pmbootstrap init` once to create `~/.local/var/pmbootstrap/cache_git/pmaports`, copy `pmaports/*` into `~/.local/var/pmbootstrap/cache_git/pmaports/device/downstream/`, then re-run `pmbootstrap init` and select `motorola` / `devonn`.)*

### 4.2 Build Packages & Export Images
Build with Full Disk Encryption (LUKS2 + `unl0kr` on-screen touch unlock, default passphrase `147147`):
```bash
./scripts/build-images.sh
```

Or build without FDE (for unattended/headless development):
```bash
./scripts/build-images.sh --no-fde
```

To customize the user password and LUKS passphrase:
```bash
FDE_PASS=123456 USER_PASS=123456 ./scripts/build-images.sh
```

> **Note on `--no-cross`**: `build-images.sh` passes `--no-cross` before `build` because `device-motorola-devonn` compiles native C helpers and the freestanding Bionic shim (`libdevonn_bionic_shim.so`) inside the `aarch64` buildroot.

When finished, `/tmp/postmarketOS-export/` contains:
- `boot.img` (~16 MiB, Boot Header v4 with `5.10.218-android12-9-nura`)
- `vendor_boot.img` (~23 MiB, `VNDRBOOT` v4 with LZ4 initramfs, `mt6855-motorola-devonn.dtb`, and `unl0kr` if FDE enabled)
- `motorola-devonn.img` (~4.1 GiB, GPT image with `pmOS_boot` + `pmOS_root`)

---

## 5. Flash to `slot_a` (Preserving TWRP on `slot_b`)

1. **Back up all Android userdata** — flashing `userdata` wipes internal user data (while leaving `super`, `nvdata`, `nvcfg`, and `slot_b` untouched).
2. Reboot into fastboot (`adb reboot bootloader` or hold **Volume Down + Power**).
3. Flash using the interactive safety-checked helper:
   ```bash
   ./scripts/flash.sh
   ```
   Or manually:
   ```bash
   fastboot set_active a
   fastboot --disable-verity --disable-verification flash vbmeta_a stock-fw-boot/vbmeta.img
   fastboot flash boot_a /tmp/postmarketOS-export/boot.img
   fastboot flash vendor_boot_a /tmp/postmarketOS-export/vendor_boot.img
   fastboot flash userdata /tmp/postmarketOS-export/motorola-devonn.img
   fastboot reboot
   ```

> **Why `fastboot boot` is not used**: Motorola's LK bootloader (`MBM-3.1-devonn_g_vext`) does not implement `fastboot boot` for Boot Header v4; images must be flashed to `boot_a` + `vendor_boot_a`.

---

## 6. Post-Boot Verification Checklist

Once booted (after tapping the FDE passphrase in `unl0kr` if FDE is enabled), connect over USB networking:
```bash
ssh user@172.16.42.1
```

Run the quick verification suite:
```bash
# Storage & FDE
lsblk -f
df -h /

# Systemd hardware services (all 5 should be active)
systemctl is-active devonn-battery.service devonn-sensor-proxy.service \
    devonn-wmt.service devonn-bt-hci.service devonn-gps.service

# Wi-Fi & Bluetooth
nmcli dev status
bluetoothctl list

# GPS / GNSS & Geoclue
devonn-gps status
timeout 10 devonn-gps monitor

# Audio (PipeWire / WirePlumber)
XDG_RUNTIME_DIR=/run/user/10000 wpctl status

# Battery & Sensors
upower -i /org/freedesktop/UPower/devices/battery_battery
sudo devonn-sensors --once

# Camera Flash & Sensor I2C Probe
sudo devonn-flashlight on 1 && sleep 1 && sudo devonn-flashlight off
sudo devonn-camera-probe
```
