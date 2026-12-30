# Full Disk Encryption (FDE) Status & Flash Guide (`motorola-devonn`)

**Current Status:** ⏸️ **Paused awaiting physical access to device** (built, verified, and ready to flash).

## What Is Already Completed & Verified

1. **Kernel Cryptographic Support (`5.10.218-android12-9-nura`)**
   - `CONFIG_BLK_DEV_DM=y`, `CONFIG_DM_CRYPT=y`, `CONFIG_CRYPTO_XTS=y`, `CONFIG_CRYPTO_AES=y`
   - Hardware ARMv8 Crypto Extensions active: `CONFIG_CRYPTO_AES_ARM64_CE=y`, `CONFIG_CRYPTO_AES_ARM64_CE_BLK=y`
   - Live LUKS2 `dm-crypt` test passed on the phone (`/dev/mapper/test_luks_map`, `aes-xts-plain64`, 512-bit key, 4096-byte sectors, `--perf-no_read_workqueue --perf-no_write_workqueue`).

2. **`unl0kr` DRM On-Screen Touch Unlocker Verified Live**
   - Packaged `10-devonn-unl0kr.conf` (`[general]\nbackend=drm`) into `device-motorola-devonn` (`1-r14`).
   - Dry-ran `unl0kr 3.6.0` live on the running phone (`/dev/dri/card0` + `chipone-tddi` touchscreen):
     - Opened DRM display cleanly (`Found backend: drm`, `Using DRM backend`).
     - Attached input devices: `chipone-tddi`, `mtk-kpd`, `mtk-pmic-keys`.

3. **FDE Images Built, Exported & Audited**
   - Exported to `/tmp/postmarketOS-export/` (using `device-motorola-devonn` `1-r15`, KDE Plasma Mobile — includes `devonn-gpsd` + Geoclue NMEA + Geoclue Compass D-Bus fix + `10-devonn-unl0kr.conf`):
     - `boot.img` (`16 MiB`, Android Boot Image Header v4, kernel `5.10.218-android12-9-nura`)
     - `vendor_boot.img` (`23 MiB`, `VNDRBOOT` v4, `k_addr=0x40000000`, `r_addr=0x66f00000`, `ramdisk_sz=23413546`)
     - `motorola-devonn.img` (`4.1 GiB`, GPT with `pmOS_boot` + LUKS2 encrypted `pmOS_root`, passphrase **`147147`**)
   - Verified `vendor_boot.img` initramfs contents:
     - `/hooks/00-device-motorola-devonn.sh` (`r15`)
     - `/etc/modprobe.d/00-devonn-initfs.conf`
     - `/usr/lib/modules/5.10.218-android12-9-nura/extra/mediatek-drm.ko`
     - `/usr/lib/modules/5.10.218-android12-9-nura/extra/chipone_tddi_fhd_mmi.ko` + `/usr/lib/firmware/ICNL9922.bin`
     - `/usr/bin/unl0kr`, `/usr/bin/fde-unlock`, `/sbin/cryptsetup`
     - `/usr/share/unl0kr/unl0kr.conf.d/10-devonn-unl0kr.conf`

4. **Why Flashing Was Paused**
   - On boot, initramfs pauses at the `unl0kr` touchscreen passphrase screen before starting `sshd`.
   - Physical access to the touchscreen is required to tap `147147` and complete the unlock (or to hold Volume Down + Power if recovery is ever needed).

---

## Exact Steps When You Are Back Home

### Step 1: Rebuild (Only If Packages Were Updated Later)
If `/tmp/postmarketOS-export/` is still current (check timestamps) and no newer `device-motorola-devonn` release was built, skip directly to Step 2. Otherwise:
```bash
pmbootstrap -y --no-cross build --force device-motorola-devonn
pmbootstrap -y zap -r
PMB_FDE_PASSWORD=147147 pmbootstrap -y --no-cross install --fde --password 147147 --filesystem ext4
pmbootstrap export
```

### Step 2: Reboot Phone to Fastboot Bootloader
Either over SSH from the live Nura boot (kernel `syscon_reboot_mode` supports `mode-bootloader`):
```bash
ssh user@172.16.42.1 'sudo systemctl reboot bootloader'
```
Or physically hold **Volume Down + Power**. Verify detection:
```bash
fastboot devices
```

### Step 3: Flash FDE Images to `slot_a` (Preserves TWRP on `slot_b`)
```bash
fastboot set_active a
fastboot --disable-verity --disable-verification flash vbmeta_a stock-fw-boot/vbmeta.img
fastboot flash boot_a /tmp/postmarketOS-export/boot.img
fastboot flash vendor_boot_a /tmp/postmarketOS-export/vendor_boot.img
fastboot flash userdata /tmp/postmarketOS-export/motorola-devonn.img
fastboot reboot
```

### Step 4: Unlock & Verify
1. Watch the phone boot through the Motorola logo -> Nura splash -> **`unl0kr` on-screen keyboard**.
2. Tap passphrase **`147147`** on the touchscreen and submit.
3. Verify it auto-expands the encrypted root partition and boots into **KDE Plasma Mobile**.
4. Verify over SSH (`ssh user@172.16.42.1`):
   ```bash
   lsblk -f                              # /dev/mapper/root (crypto_LUKS -> ext4, ~107 GiB)
   cryptsetup status root                # LUKS2 aes-xts-plain64 active
   nmcli dev wifi list                   # Wi-Fi wlan0 auto-started
   bluetoothctl list                     # Bluetooth hci0 auto-started
   devonn-gps status                     # GNSS mnld daemon active & Geoclue socket ready
   XDG_RUNTIME_DIR=/run/user/10000 wpctl status  # Internal Stereo Speakers & Mic active
   upower -i /org/freedesktop/UPower/devices/battery_battery
   gdbus introspect --system --dest net.hadess.SensorProxy --object-path /net/hadess/SensorProxy
   ```

### Recovery Fallback (If Needed)
`slot_b` retains TWRP recovery. From `fastboot`:
```bash
fastboot set_active b
# Select "Recovery Mode" with Volume keys -> Power
```
