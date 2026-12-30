# Porting Log & Changelog (`motorola-devonn`)

Chronological record of milestones, root-cause fixes, and package revisions (`device-motorola-devonn` `1-r0` through `1-r15`).

---

## `1-r15` — Live GNSS / Geoclue Integration & Geoclue Compass Fix
- **GPS / GNSS Working**:
  - Built freestanding source-compiled Bionic `LD_PRELOAD` shim (`devonn-bionic-shim.c` → `/usr/lib/devonn/libdevonn_bionic_shim.so`, zero `musl` `DT_NEEDED`).
  - Added `devonn-gpsd` + `devonn-gps` CLI + `devonn-gps.service`: dynamically parses Android `super` LP metadata, mounts `system_a`/`vendor_a` (`erofs`) and `nvdata`/`nvcfg` read-only under `/run/devonn-android`, runs MediaTek `/vendor/bin/mnld` via `/system/bin/bootstrap/linker64`, powers GNSS RF on-demand over `\0mtk_hal2mnl` / `\0mtk_mnl2hal`, and sanitizes MediaTek's no-fix `8960.0000` NMEA coordinates.
  - Added `/etc/geoclue/conf.d/50-devonn-gps.conf` (`nmea-socket=/run/devonn-gps.sock`); verified live 1 Hz multi-constellation NMEA-0183 streaming and Geoclue `GClueNMEASource` accuracy level `8`.
- **Geoclue Compass Fix**: Registered `net.hadess.SensorProxy.Compass` on `/net/hadess/SensorProxy/Compass` in `devonn-sensor-proxy` and verified live QMC6308 heading (`208.5°`).
- **Documentation & Reproducibility**: Added `scripts/extract-stock-blobs.sh`, `scripts/build-kernel.sh`, `scripts/build-images.sh`, `scripts/flash.sh`, `kernel/devonn-nura.fragment`, `docs/BUILD-FROM-SCRATCH.md`, `docs/ARCHITECTURE.md`, `docs/TROUBLESHOOTING.md`, `FDE-STATUS.md`, `LICENSE`, and `.gitignore`.

## `1-r14` — Full Disk Encryption (`unl0kr`), Cold-Boot Audio & Bluetooth Stability, Camera I2C Probe
- **FDE**: Verified LUKS2 (`aes-xts-plain64`, ARMv8 CE) and live `unl0kr` DRM backend on `/dev/dri/card0` + `chipone-tddi`; packaged `10-devonn-unl0kr.conf` and exported FDE Plasma Mobile images (`FDE-STATUS.md`).
- **Cold-Boot Audio Fix**: Diagnosed `spa.alsa: Unable to load mixer: Operation not permitted` caused by WirePlumber/PipeWire systemd `SystemCallFilter=` on GKI 5.10 + musl; fixed via `10-devonn-gki.conf` drop-ins for system and user services.
- **Cold-Boot Bluetooth Fix**: Delayed `/run/devonn-wmt.ready` until after `wlan0` finishes ConnSys firmware init + 1s settle, and handled `EIO` chip resets cleanly in `devonn-bt-hci`.
- **Display DPMS Stability**: Packaged `/etc/xdg/powerdevilrc` (`TurnOffDisplayWhenIdle=false`) to prevent `mtcmos off` CMDQ errors on idle.
- **Camera Hardware Verification**: Added `devonn-camera-probe` verifying all 4 MIPI CSI-2 sensors (`s5kjn1`, `hi1634q`, `gc02m1`, `ov02b10`) and EEPROM CRC16 over I2C; blacklisted the 6 uninitialized ISP6s DMA modules (`camera_isp`, `camera_dip_isp6s`, etc.) that cause watchdog resets without Android `camerahalserver`.

## `1-r12` – `1-r13` — Full Peripheral Bring-Up (Audio, Wi-Fi, Bluetooth, Sensors, Battery, Flash, Haptics, OTG)
- **Wi-Fi 6**: Wrote `devonn-wmt-init` replacing Android's `wmt_loader`/`wmt_launcher`; verified dual-band 2.4/5 GHz `wlan0` with NetworkManager.
- **Bluetooth 5.3**: Wrote `devonn-bt-hci` PTY/`N_HCI` bridge with `WMT_IOCTL_GET_CONSYS_STATE` (`0xc008a01a`) STP-PSM RX flushing and `LMP_SYNC_TRAIN` filtering; verified BlueZ 5.88 Classic + BLE discovery.
- **Audio**: Wrote ALSA UCM2 (`mt6855-mt6369.conf` + `HiFi.conf`) routing `DL2` (`hw:0,2`) to dual `aw883xx` Smart PAs and `VUL12`/`UL1` (`hw:0,10`) mic.
- **All 5 SCP Sensors**: Wrote `devonn-sensors` & `devonn-sensor-proxy` (`bmi3xy`, `qmc6308`, `tmd2755x12_als`, `tmd2755x12_ps`, `bmp580`) exposing `net.hadess.SensorProxy`.
- **Battery, Flash, Haptics & OTG**: Added `devonn-battery` (`mt6375`), `devonn-flashlight` (`aw36515`), verified `aw862x` haptics with `feedbackd`, and verified `tcpc_mt6375` + `musb-hdrc` OTG dual-role support.

## `1-r6` – `1-r11` — First-Boot Display, Touchscreen, UFS Storage & KDE Plasma Mobile
- Solved MediaTek MT6855 parallel `udevd` module-probing hangs using `00-devonn-initfs.conf` temporary blacklist + strict sequential `modules-initfs` load order in `initfs-hook.sh`.
- Added early `mtk_wdt` loading to prevent TOPRGU hardware watchdog resets during boot.
- Unbound GKI `dummy_udc.0` and added `musb-hdrc` `cmode=3` fallback so `usb0` (`172.16.42.1`) reliably comes up in both initramfs and rootfs.
- Brought up `mediatek-drm` (`DSI-1`, `1080x2400` + `aw99703-bl`), `chipone_tddi_fhd_mmi` touchscreen (`ICNL9922.bin`), UFS `/dev/sdc75` auto-resize (~107.1 GiB), and KDE Plasma Mobile Wayland (`Mesa llvmpipe` GLES 3.2).

## `1-r0` – `1-r5` — KMI-Exact GKI `5.10.218` Kernel & Boot Header v4 Packaging
- Extracted stock `U1TOS34.1-157-5-25` firmware (`vendor_boot.img`, `super`, `vendor_a`, `vendor_dlkm_a`, `vbmeta.img`).
- Built AOSP GKI `5.10.218` (`124993efd06e`) with Clang `r416183b` achieving **0 KMI CRC mismatches** across all 367 vendor `.ko` modules.
- Configured `deviceinfo` for Android Boot Image Header v4 (`boot_a` + `vendor_boot_a` + `vbmeta_a`) with `ramoops` logging (`0x48090000`) and preserved TWRP recovery on `slot_b`.
