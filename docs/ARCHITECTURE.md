# Technical Architecture & Engineering Deep Dive (`motorola-devonn`)

This document explains how every subsystem of the **Motorola Moto G Power 5G (2023)** (`devonn`, MediaTek Dimensity 930 / `MT6855`) was brought up on Nura (postmarketOS) with KDE Plasma Mobile.

---

## 1. Kernel & KMI Strategy (`5.10.218-android12-9-nura`)

Stock Android 14 on `devonn` ships an Android 12 GKI `5.10.218` kernel (`boot_a`) paired with **367 out-of-tree MediaTek and Motorola `.ko` modules** split across `vendor_boot` ramdisk and `vendor_dlkm`.

### Why KMI-Exact GKI Instead of Rebuilding Out-of-Tree Modules
- Stock GKI enables `CONFIG_MODVERSIONS=y`, `CONFIG_CFI_CLANG=y`, `CONFIG_SHADOW_CALL_STACK=y`, and `CONFIG_LTO_CLANG_*`.
- Changing any exported kernel struct layout or compiler ABI breaks module loading with `disagrees about version of symbol`.
- By starting from the exact AOSP `kernel/common` commit `124993efd06e` compiled with AOSP Clang `r416183b` and applying only the 16 non-ABI-breaking options in [kernel/devonn-nura.fragment](../kernel/devonn-nura.fragment) (`CONFIG_DEVTMPFS`, `CONFIG_VT`, `CONFIG_UDMABUF`, `CONFIG_LTO_CLANG_THIN`, disabling `CONFIG_TRIM_UNUSED_KSYMS`), we obtain full Linux/systemd/DRM/FDE support with **0 CRC mismatches across all 367 vendor `.ko` modules** (verified by [scripts/check_kmi_crcs.py](../scripts/check_kmi_crcs.py)).

---

## 2. Boot Chain & Initramfs Sequencing (Boot Header v4)

### Android Boot Image Header v4 Layout
- `boot_a`: Kernel (`Image.gz`), no ramdisk (`header_version=4`).
- `vendor_boot_a`: `VNDRBOOT` v4 header (`page_size=4096`, `kernel_offset=0x00000000`, `ramdisk_offset=0x26f00000`, `tags_offset=0x07c80000`, `dtb_offset=0x07c80000`, `base=0x40000000`), LZ4-compressed postmarketOS initramfs, and `mt6855-motorola-devonn.dtb`.
- `vbmeta_a`: Flashed with `--disable-verity --disable-verification`.
- `userdata` (`/dev/sdc75`): GPT subpartitioned image containing `pmOS_boot` (ext2) and `pmOS_root` (ext4 or LUKS2-encrypted ext4), auto-expanded to ~107.1 GiB on first boot.
- `slot_b`: Untouched TWRP recovery slot.

### Solving Early Boot Race Conditions (`initfs-hook.sh`)
Booting MediaTek MT6855 modules in parallel via `udevd` causes hard hangs and watchdog resets due to strict clock, mailbox, PMIC, and SPMI probe ordering. Our [initfs-hook.sh](../pmaports/device-motorola-devonn/initfs-hook.sh) solves this cleanly:
1. **Temporary udev block**: `10-device-motorola-devonn.files` installs `/etc/modprobe.d/00-devonn-initfs.conf` inside initramfs to prevent premature parallel auto-loading by `udevd`.
2. **Unbind `dummy_udc.0` / `dummy_hcd.0`**: Android GKI builds `dummy_hcd` into the kernel, which otherwise steals `configfs` USB gadget binding from `musb-hdrc`.
3. **Service hardware watchdog immediately**: Loads `mtk_wdt` first so MediaTek's TOPRGU watchdog is pinged within seconds of kernel entry.
4. **Strict sequential loading**: Walks `/usr/lib/modules/initramfs.load` (`modules-initfs`) in verified hardware dependency order (clocks → mailbox/tinysys-scmi/sspm → SPMI/MT6369/MT6375 PMICs → UFS `phy-mtk-ufs` + `ufs-mediatek-mod` → DRM `mediatek-drm` + `aw99703-bl` → touchscreen `chipone_tddi_fhd_mmi` → USB `extcon-mtk-usb` + `musb_main`).
5. **Lift blacklist & bring up display/USB**: Removes `00-devonn-initfs.conf`, reloads `udevd`, sets `aw99703-bl` brightness to `1400`, starts splash / `unl0kr`, and binds `usb0` (`cdc_ncm`) to `musb-hdrc` (forcing MediaTek `cmode=3` device mode if `extcon` has not yet notified).

---

## 3. Display, Touchscreen & Wayland Compositing

- **DRM/KMS**: `mediatek-drm` exposes `/dev/dri/card0` (`DSI-1`, `1080x2400` at 60 / 90 / 120 Hz) and backlight `/sys/class/backlight/aw99703-bl` (`0..2047`).
- **KWin Wayland**: Runs with `KWIN_DRM_DEVICES=/dev/dri/card0`, `KWIN_DRM_USE_MODIFIERS=0`, `WLR_RENDERER_ALLOW_SOFTWARE=1`, and `GSK_RENDERER=cairo` ([50-devonn-env.conf](../pmaports/device-motorola-devonn/50-devonn-env.conf)) using **Mesa `llvmpipe` OpenGL ES 3.2**.
- **DPMS / PowerDevil**: Without Android's Trustonic MTEE display session, turning the MIPI-DSI MTCMOS domain fully off causes CMDQ secure-path errors. [powerdevilrc](../pmaports/device-motorola-devonn/powerdevilrc) sets `DimDisplayWhenIdle=true` and `TurnOffDisplayWhenIdle=false` so the screen dims cleanly without triggering MTCMOS off faults.
- **Touchscreen & Keys**: `chipone_tddi_fhd_mmi` (`/dev/input/event2`, firmware `ICNL9922.bin`), `mtk-pmic-keys` (`event0`), and `mtk-kpd` (`event1`) work in both initramfs (`unl0kr`) and Plasma Mobile.

---

## 4. Audio (ALSA UCM2 + PipeWire / WirePlumber)

- **Hardware**: MediaTek `MT6855` AFE + `MT6369` PMIC audio codec + dual Awinic `AW883xx` stereo smart amplifiers (`mt6855-mt6369`).
- **Routing (`HiFi.conf`)**:
  - **Stereo Speakers**: DRAM-backed `DL2` (`hw:0,2`) → `I2S3` (`Low_Jitter`) → `aw_dev_0` & `aw_dev_1` (`Music` profile).
  - **Headphones**: `DL2` (`hw:0,2`) → `ADDA_DL` → `HPL`/`HPR`.
  - **Internal Microphone**: `VUL12`/`UL1` (`hw:0,10`) ← `ADDA_UL` ← `ADC_L` / `PGA_L` (`AIN0`, `PGA1 Volume = 3`).
- **UCM2 Card/Driver Symlinks**: Both `conf.d/mt6855-mt6369/` and `conf.d/mt6855_mt6369/` symlink to `Motorola/devonn/mt6855-mt6369.conf` so ALSA matches regardless of card vs. driver lookup.
- **GKI Seccomp Fix (`10-devonn-gki.conf`)**: Upstream `pipewire.service` and `wireplumber.service` apply `SystemCallFilter=@system-service mincore`, which fails under musl + GKI 5.10 with `spa.alsa: Unable to load mixer: Operation not permitted`. Installing [10-devonn-gki.conf](../pmaports/device-motorola-devonn/10-devonn-gki.conf) under both system and user `service.d/` clears `SystemCallFilter=` and fixes cold-boot audio completely.

---

## 5. MediaTek ConnSys `soc2_2` (Wi-Fi 6, Bluetooth 5.3 & GNSS)

MediaTek `MT6855` integrates Wi-Fi, Bluetooth, and GNSS inside the ConnSys `soc2_2` (`chipid=0x6855`, A-die `0x6631`, firmware revision `1b_1`) managed over STP/WMT.

### 5.1 Wi-Fi (`devonn-wmt-init`)
[devonn-wmt-init.c](../tools/devonn-wmt-init.c) is a native Linux replacement for Android's `wmt_loader` + `wmt_launcher`:
1. Unlinks `/run/devonn-wmt.ready` at startup so dependent services wait cleanly.
2. Opens `/dev/wmtdetect`, queries chip ID (`0x6855`), sets A-die `0x6631`, and starts WMT core.
3. Configures `/dev/stpwmt` (`WMT_SOC.cfg`, BTIF STP mode `0x23`), spawns a worker thread to service kernel `srh_rom_patch` firmware requests (`soc2_2_ram_{mcu,wifi,bt}_1b_1_hdr.bin`), and powers on ConnSys.
4. Writes `'1'` to `/dev/wmtWifi` to register `wlan0` (dual-band 2.4/5 GHz Wi-Fi 6, `wlan_drv_gen4m_6855`), waits 1s for ConnSys settle, and writes `/run/devonn-wmt.ready`.

### 5.2 Bluetooth (`devonn-bt-hci`)
[devonn-bt-hci.c](../tools/devonn-bt-hci.c) bridges MediaTek's `/dev/stpbt` H4 character device to a Linux Bluetooth `hci0` controller via a raw PTY with `N_HCI` (`HCI_UART_H4`) line discipline:
- Waits for `/run/devonn-wmt.ready` (avoiding a cold-boot ConnSys chip-reset race if BT initializes before `wlan0` finishes firmware load).
- Uses non-blocking `POLLIN`-gated reads and issues `WMT_IOCTL_GET_CONSYS_STATE` (`0xc008a01a`) on `/dev/stpwmt` every 45 ms while awaiting an HCI Command Complete/Status response — solving STP-PSM power-saving sleep stalls (`command 0x1005 tx timeout`).
- Clears the `LMP_SYNC_TRAIN` feature bit in `Read Local Supported Features` responses to prevent Linux 5.10 BlueZ init errors.
- Exits cleanly on `EIO` (e.g., ConnSys whole-chip reset) so systemd automatically restarts and reattaches `hci0`.

### 5.3 GPS / GNSS (`devonn-gpsd`, `devonn-gps`, & `libdevonn_bionic_shim.so`)
MediaTek `soc2_2` uses a host-assisted GNSS baseband DSP driven by stock Android's `/vendor/bin/mnld` over `/dev/stpgps`. We bring full native Linux GNSS + Geoclue support without running an Android container:
- **Source-built Bionic Shim ([devonn-bionic-shim.c](../tools/devonn-bionic-shim.c))**: Compiled with Alpine GCC using `-shared -fPIC -ffreestanding -nostdlib -Wl,--allow-shlib-undefined` (zero `musl` `DT_NEEDED` dependencies!). Exports `__system_property_get`, `property_get`, `property_set`, and `__android_log_*` supplying `vendor.connsys.driver.ready=yes`, `vendor.service.nvram_init=Ready`, `persist.vendor.connsys.chipid=0x6855`, `vendor.connsys.adie.chipid=0x6631`, and `ro.vendor.hw.device=devonn`.
- **Read-Only Android Runtime ([devonn-gpsd](../tools/devonn-gpsd))**:
  - Parses `/dev/disk/by-partlabel/super` Android LP metadata dynamically in pure Python (`LP_GEOMETRY_MAGIC=0x616c4467`, `LP_HEADER_MAGIC=0x414c5030`), maps `system_a` & `vendor_a` read-only via `dmsetup create --readonly` + `dmsetup mknodes`, and mounts `erofs` + `nvdata`/`nvcfg` **read-only** under `/run/devonn-android` (only `/var/lib/devonn-gps` is writable for ephemeris persistence).
  - Launches `/system/bin/bootstrap/linker64 /vendor/bin/mnld` with `LD_PRELOAD=/libdevonn_bionic_shim.so` (~24 MB total RAM, zero APEX mounts required).
- **Wire Protocol & On-Demand RF Power**:
  - Binds abstract `AF_UNIX` `SOCK_DGRAM` `\0mtk_mnl2hal` (108-byte NUL-padded `sun_path`) and sends `HAL2MNL_GPS_INIT` (`<ii`, `1, 101`) to `\0mtk_hal2mnl`.
  - When any client connects to `/run/devonn-gps.sock` or `/run/devonn-gps-raw.sock`, sends `HAL2MNL_GPS_START` (`<iif`, `1, 102, 1.4`). Five seconds after the last client disconnects, sends `HAL2MNL_GPS_STOP` (`<ii`, `1, 103`) to put GNSS RF to sleep.
- **NMEA-0183 Sanitization & Geoclue**:
  - Strips MediaTek's no-fix `8960.0000,N,00000.0000,E` placeholder from `GGA`/`RMC`/`GLL` and recomputes XOR checksums so strict NMEA parsers never produce bogus fixes.
  - Feeds Geoclue directly via `/etc/geoclue/conf.d/50-devonn-gps.conf` (`[network-nmea]\nenable=true\nnmea-socket=/run/devonn-gps.sock`), giving Geoclue accuracy level `8` (`EXACT`).

---

## 6. Sensors, Battery, Flash, Haptics & USB OTG

- **SCP Sensor Hub ([devonn-sensors.c](../tools/devonn-sensors.c) & [devonn-sensor-proxy](../tools/devonn-sensor-proxy))**: Talks to MediaTek's SCP `/dev/hf_manager` (`HF_MANAGER_REQUEST_SENSOR_INFO` `0xC0446106` + `HF_ENABLE`/`HF_DISABLE` batch writes) to stream calibrated data from all 5 physical sensors (`bmi3xy` accel, `qmc6308` magnetometer, `tmd2755x12_als` light, `tmd2755x12_ps` proximity, `bmp580` barometer) and exposes `net.hadess.SensorProxy` at `/net/hadess/SensorProxy` plus `net.hadess.SensorProxy.Compass` at `/net/hadess/SensorProxy/Compass` (required by Geoclue).
- **Battery ([devonn-battery.c](../tools/devonn-battery.c))**: Synchronizes `mt6375-battery` + `mt6375-charger` + `mtk-master-charger` sysfs properties for `upowerd` and Plasma Mobile.
- **Camera Flash ([devonn-flashlight.c](../tools/devonn-flashlight.c))**: Controls Awinic `aw36515` via `/sys/class/flashlight_core/flashlight/flashlight_torch`.
- **Haptics**: Awinic `aw862x` LRA (`/sys/class/leds/vibrator`) works out of the box with `feedbackd`.
- **USB OTG**: `tcpc_mt6375` (`Try.SNK` Dual-Role Type-C PD) + `rt_pd_manager` + `extcon-mtk-usb` (`USB` / `USB-HOST`) + `musb_boost` 5V VBUS regulator + `musb-hdrc`.

---

## 7. Hardware Limitations & Future Work

### 7.1 Camera Capture (Partial — Hardware/I2C Verified, No V4L2 Capture)
- [devonn-camera-probe.c](../tools/devonn-camera-probe.c) uses `/dev/kd_camera_hw` (`SENSOR_FEATURE_SET_DRIVER = 3107`) with `camera_ldo`, `camera_eeprom`, and `imgsensor_isp6s` to power on and verify all 4 MIPI CSI-2 sensors and EEPROM CRC16 over I2C (`s5kjn1` 50 MP, `hi1634q` 16 MP, `gc02m1` 2 MP, `ov02b10` 2 MP).
- Frame capture in standard Linux V4L2/libcamera apps is **not implemented** because MediaTek's downstream ISP6s driver exposes proprietary DMA ioctls designed exclusively for Android's closed-source `camerahalserver` (`android.hardware.camera.provider@2.6-impl-mediatek.so` + 50+ `libcam.*`/`libmtkcam*` Bionic libraries + `hwservicemanager` + `gralloc.rogue.so`).
- The 6 ISP DMA modules (`camera_isp`, `camera_dip_isp6s`, `camera_fdvt_isp51`, `camera_wpe_isp6s`, `camera_mfb_isp6s`, `camera_rsc_isp60`) are blacklisted in [devonn-blacklist.conf](../pmaports/device-motorola-devonn/devonn-blacklist.conf) because probing them without Android's `camerahalserver` / Trustonic MTEE session triggers a hardware reset.

### 7.2 3D Hardware Acceleration (Partial — Software OpenGL ES 3.2 `llvmpipe`)
- The GPU is an Imagination PowerVR Rogue **IMG BXM-8-256** (`BVNC 35.3.408.101`, Rogue DDK `1.15@6133110`, Android `libEGL_mtk.so`/`libGLESv2_mtk.so`/`vulkan.mtk.so`/`gralloc.rogue.so` targeting `pvrsrvkm_mt6855_sec.ko`).
- No open-source Mesa Gallium or Vulkan driver supports `BVNC 35.3.408.101` or the downstream `pvrsrvkm_mt6855_sec` kernel UABI.
- Mesa `llvmpipe` provides full OpenGL ES 3.2 compositing on the 8-core Dimensity 930 CPU.

### 7.3 Hardware Video Codecs (`/dev/video0..2`)
- `/dev/video0` (`mtk-jpeg-enc`), `/dev/video1` (`mtk-vcodec-enc`), and `/dev/video2` (`mtk-vcodec-dec`) register cleanly and enumerate JFIF JPEG, H.264, H.265, VP8, VP9, and NV12/YV12 formats.
- `mtk-vcodec-enc`/`dec` currently hit a VCP (Video Co-Processor) clock/wakeup timeout (`[VCP] vcp_set_clk: fail clk 0`), so hardware video acceleration is not yet active.
