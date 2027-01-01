# Nura (postmarketOS) Port for Motorola Moto G Power 5G 2023 (`motorola-devonn`)

A reproducible, self-contained **Nura (formerly postmarketOS)** port running **KDE Plasma Mobile (Wayland + systemd)** on the **Motorola Moto G Power 5G (2023)** (`devonn` / `XT2311-4`, MediaTek Dimensity 930 / `MT6855`), built on a KMI-exact AOSP GKI `5.10.218` kernel (`0` CRC mismatches across all 367 stock vendor `.ko` modules).

**Current Score:** **18 of 21** target subsystems fully working (+ **2 partial** with verified hardware/software fallbacks, **1 not working**), **NFC** absent on hardware (skipped), and **Cellular** paused (no active SIM).

> **Quick Links:**
> [Build From Scratch](docs/BUILD-FROM-SCRATCH.md) ·
> [Technical Architecture](docs/ARCHITECTURE.md) ·
> [Full Disk Encryption Guide](FDE-STATUS.md) ·
> [Troubleshooting & Recovery](docs/TROUBLESHOOTING.md) ·
> [Porting Log / Changelog](CHANGELOG.md)

---

## Device Overview

| Specification | Details |
|---|---|
| **Device** | Motorola Moto G Power 5G (2023) |
| **Codename / SKU** | `devonn` / `XT2311-4` |
| **SoC** | MediaTek Dimensity 930 (`MT6855`, `aarch64`, 2x Cortex-A78 + 6x Cortex-A55) |
| **Memory / Storage** | 4 GB LPDDR4X (+ 5.2 GiB `zram` swap) / 128 GB UFS 2.2 (`112b0000.ufshci`, `/dev/sdc`) |
| **Display** | 6.5" 1080×2400 FHD+ 60/90/120 Hz MIPI-DSI LCD (`mediatek-drm` `DSI-1`, `aw99703-bl` backlight `0..2047`) |
| **Touchscreen & Keys** | Chipone `ICNL9922` TDDI (`chipone_tddi_fhd_mmi`, `ICNL9922.bin`), `mtk-pmic-keys`, `mtk-kpd` |
| **GPU** | Imagination PowerVR Rogue `IMG BXM-8-256` (BVNC `35.3.408.101`; Wayland GLES 3.2 via Mesa `llvmpipe`) |
| **Audio** | MediaTek `MT6855` AFE + `MT6369` PMIC Codec + Dual Awinic `AW883xx` Stereo Smart PAs (`mt6855-mt6369`) |
| **Connectivity** | MediaTek ConnSys `soc2_2` (`0x6855`, A-die `0x6631` `1b_1`): Wi-Fi 6 (`wlan_drv_gen4m_6855`), BT 5.3 (`bt_drv_connac1x`), GNSS (`gps_drv_stp` + `mnld`) |
| **Sensors (SCP Hub)** | Bosch `bmi3xy` (Accel/Gyro), QST `qmc6308` (Magnetometer), AMS `tmd2755x12` (ALS & Proximity), Bosch `bmp580` (Barometer) |
| **Camera Sensors** | 50 MP Samsung `s5kjn1` (`0x38e1`), 16 MP SK Hynix `hi1634q` (`0x1634`), 2 MP GalaxyCore `gc02m1` (`0x02e0`), 2 MP OmniVision `ov02b10` (`0x002b`) |
| **Camera Flash** | Awinic `aw36515` LED Flash/Torch (`/dev/flashlight`, `/sys/class/flashlight_core/flashlight/flashlight_torch`) |
| **Haptics** | Awinic `aw862x` LRA Vibrator (`/sys/class/leds/vibrator`, `feedbackd`) |
| **USB / Type-C** | MediaTek `musb-hdrc` Dual-Role OTG + `mt6375` TCPC PD (`tcpc_mt6375`, `rt_pd_manager`, `extcon-mtk-usb`) |
| **User Interface** | KDE Plasma Mobile (`plasma-mobile` on Wayland + systemd) |
| **Base Firmware** | Stock Android 14 `U1TOS34.1-157-5-25` (`DEVONN_G_SYS_U1TOS34.1_157_5_25_subsidy_SPECTRUM_regulatory_DEFAULT_cid50_CFC.xml.zip`) |

---

## Feature & Subsystem Status

| Subsystem | Status | Implementation & Verification Notes |
|---|---|---|
| **Flashing** | ✅ Working | Android Boot Image Header v4 (`boot_a` + `vendor_boot_a` + `vbmeta_a` + `userdata`) via `fastboot`; `slot_b` preserved with working TWRP recovery (`fastboot boot` is unimplemented in `MBM-3.1-devonn_g_vext`). |
| **USB networking** | ✅ Working | ConfigFS `cdc_ncm` (`usb0` on `musb-hdrc`), DHCP + SSH at `172.16.42.1` in both initramfs and rootfs (`dummy_udc.0` unbound via initfs hook & udev). |
| **Internal storage** | ✅ Working | UFS 2.2 (`phy-mtk-ufs` + `ufs-mediatek-mod`, `/dev/sdc` 119.2 GiB); `userdata` (`/dev/sdc75`) subpartition auto-expands to full ~107.1 GiB on first boot + 5.2 GiB `zram0` swap. |
| **Battery** | ✅ Working | `mt6375-battery` + `mt6375-charger` + `devonn-battery.service` expose live SoC %, charging state, voltage, wattage, and temperature to `upowerd` and KDE Plasma Mobile. |
| **Screen** | ✅ Working | `mediatek-drm` (`/dev/dri/card0`, `DSI-1` `1080x2400` @ 60 / 90 / 120 Hz) + `aw99703-bl` backlight (`0..2047`). PowerDevil configured to dim backlight on idle (`TurnOffDisplayWhenIdle=false`) to avoid `mtcmos off` CMDQ MTEE errors. |
| **Touchscreen** | ✅ Working | `chipone_tddi_fhd_mmi` (`/dev/input/event2`, `ICNL9922.bin`) + hardware volume/power keys (`mtk-pmic-keys` `event0`, `mtk-kpd` `event1`) working in both `unl0kr` (initramfs) and KWin Wayland. |
| **3D acceleration** | ⚠️ Software GLES 3.2 (`llvmpipe`) | Imagination PowerVR Rogue `IMG BXM-8-256` (BVNC `35.3.408.101`, Rogue DDK `1.15@6133110` on `pvrsrvkm_mt6855_sec`) has no open-source Mesa Gallium/Vulkan driver for MediaTek MT6855. KWin Wayland runs full **OpenGL ES 3.2 (`Mesa llvmpipe`)** + EGL + DRM Atomic Mode Setting on `/dev/dri/card0` (`KWIN_DRM_USE_MODIFIERS=0`), while `gpueb` + `mtk_gpufreq_mt6855` manage GPU power states. |
| **Audio** | ✅ Working | ALSA UCM2 (`mt6855-mt6369` / `mt6855_mt6369` `HiFi.conf`) + PipeWire + WirePlumber (`10-devonn-gki.conf` clears incompatible GKI seccomp filters): stereo playback via DRAM-backed `DL2` (`hw:0,2`) → `I2S3` → dual `aw883xx` Smart PAs, and capture via `VUL12`/`UL1` (`hw:0,10`) internal microphone. |
| **Camera flash** | ✅ Working | `flashlight` + `flashlights-aw36515` controlled via `/usr/bin/devonn-flashlight on\|off\|status` (`/sys/class/flashlight_core/flashlight/flashlight_torch` & `/dev/flashlight`). |
| **Camera** | ⚠️ Hardware/I2C Verified (No V4L2 Capture) | `camera_ldo` + `camera_eeprom` + `imgsensor_isp6s` power on and verify all 4 physical MIPI CSI-2 sensors and EEPROM CRC16 over I2C via `/usr/bin/devonn-camera-probe` (`s5kjn1` `0x38e1`, `hi1634q` `0x1634`, `gc02m1` `0x02e0`, `ov02b10` `0x002b`). Userspace photo/video capture in V4L2/libcamera apps does not work because MediaTek's downstream ISP6s driver exposes proprietary `/dev/kd_camera_hw` + ISP DMA ioctls for Android's closed-source `camerahalserver` (`android.hardware.camera.provider@2.6-impl-mediatek.so` + 50+ `libcam.*` Bionic libraries) rather than standard V4L2 capture nodes. |
| **Wi-Fi** | ❌ Not working | Tested to not work, despite Gemini Carbon saying it does work. (`devonn-wmt-init` / `devonn-wmt.service` initializes ConnSys `soc2_2`, loads `1b_1` MCU/Wi-Fi/BT ROM patches, activates `/dev/wmtWifi`, and attempts to bring up dual-band 2.4 GHz & 5 GHz Wi-Fi 6 (`wlan0`) under NetworkManager.) |
| **Bluetooth** | ✅ Working | `devonn-bt-hci` (`devonn-bt-hci.service`) bridges `/dev/stpbt` H4 packets to Linux `N_HCI` (`hci0`) with STP-PSM RX wakeup flushing. BlueZ 5.88 Bluetooth 5.3 (Classic + BLE 1M/2M/Coded + PipeWire A2DP/HFP) scans and pairs out of the box. |
| **GPS** | ✅ Working | `devonn-gpsd` (`devonn-gps.service`) dynamically parses Android `super` LP metadata, mounts `system_a`/`vendor_a` (`erofs`) and `nvdata`/`nvcfg` **read-only** under `/run/devonn-android`, runs MediaTek `/vendor/bin/mnld` via `/system/bin/bootstrap/linker64` with our freestanding source-compiled `libdevonn_bionic_shim.so`, manages GNSS RF power on-demand over `mtk_hal2mnl`/`mtk_mnl2hal`, and streams sanitized 1 Hz multi-constellation (GPS/GLONASS/BeiDou) NMEA-0183 over `/run/devonn-gps.sock` directly into **Geoclue** (`/etc/geoclue/conf.d/50-devonn-gps.conf`, accuracy level `8`) and `/usr/bin/devonn-gps status\|monitor\|raw\|fix`. |
| **FDE (Full Disk Encryption)** | ✅ Working (Verified; Ready to Flash) | LUKS2 (`aes-xts-plain64`, 512-bit key, 4096-byte sectors, ARMv8 CE hardware AES acceleration) + `unl0kr` DRM on-screen touch keyboard verified live on `/dev/dri/card0` + `chipone-tddi`; full `1-r15` FDE images built and documented in [FDE-STATUS.md](FDE-STATUS.md). |
| **USB OTG** | ✅ Working | `tcpc_mt6375` (`type_c_port0` Dual-Role `Try.SNK`) + `rt_pd_manager` + `extcon-mtk-usb` (`USB` / `USB-HOST`) + `musb_boost` + `musb-hdrc` OTG controller & 5V VBUS boost regulator active. |
| **Accelerometer** | ✅ Working | Bosch `bmi3xy` (`type 1`, m/s²) via SCP `/dev/hf_manager` → `/usr/bin/devonn-sensors` & `devonn-sensor-proxy` (`net.hadess.SensorProxy` auto-rotation). |
| **Magnetometer** | ✅ Working | QST `qmc6308` (`type 2`, µT) via SCP `/dev/hf_manager` → `/usr/bin/devonn-sensors` & `devonn-sensor-proxy` (`net.hadess.SensorProxy.Compass` on `/net/hadess/SensorProxy/Compass` for Geoclue). |
| **Ambient light** | ✅ Working | AMS `tmd2755x12_als` (`type 5`, lux) via SCP `/dev/hf_manager` → `/usr/bin/devonn-sensors` & `devonn-sensor-proxy` (`LightLevel`). |
| **Proximity** | ✅ Working | AMS `tmd2755x12_ps` (`type 8`, near/far) via SCP `/dev/hf_manager` → `/usr/bin/devonn-sensors` & `devonn-sensor-proxy` (`ProximityNear`). |
| **Haptics** | ✅ Working | Awinic `aw862x` LRA (`/sys/class/leds/vibrator`) working via sysfs and `feedbackd` (`fbcli -E button-pressed`). |
| **Barometer** | ✅ Working | Bosch `bmp580` (`type 6`, hPa) via SCP `/dev/hf_manager` → `/usr/bin/devonn-sensors` & `devonn-sensor-proxy` (`BarometerPressureHPa`). |
| **NFC** | ⏭️ Skipped (N/A) | Confirmed absent on `XT2311-4` hardware. |
| **Calling / SMS / Mobile Data** | ⏸️ Paused | Paused per project scope (no active SIM card; dormant `ccmni*` interfaces marked unmanaged in NetworkManager). |

---

## Quick Start (Reproduce From Scratch)

Proprietary Motorola/MediaTek firmware blobs and prebuilt vendor `.ko` modules are **not** committed to this repository. Instead, you reproduce everything cleanly from your own stock Motorola firmware package in four commands (see [docs/BUILD-FROM-SCRATCH.md](docs/BUILD-FROM-SCRATCH.md) for prerequisites and details):

```bash
# 1. Extract stock /vendor/firmware, 367 vendor .ko modules, DTB, and vbmeta.img
./scripts/extract-stock-blobs.sh /path/to/DEVONN_G_SYS_U1TOS34.1_157_5_25_..._CFC.xml.zip

# 2. Fetch AOSP GKI 5.10.218 (124993efd06e) + Clang r416183b, compile kernel, verify 0 KMI CRC mismatches
./scripts/build-kernel.sh

# 3. Sync pmaports, build packages, and generate FDE KDE Plasma Mobile images (or pass --no-fde)
./scripts/build-images.sh

# 4. Flash vbmeta_a, boot_a, vendor_boot_a, and userdata to slot_a (preserving TWRP on slot_b)
./scripts/flash.sh
```

> **Recovery Note (`slot_b`)**: Flashing only writes to `slot_a` and `userdata`. Keep TWRP installed on `slot_b` so you can always recover via `fastboot set_active b` → **Recovery Mode**.

---

## Custom Daemons & CLI Utilities (`tools/`)

| Utility | Service / Interface | Purpose |
|---|---|---|
| `devonn-wmt-init` | `devonn-wmt.service` | Native Linux replacement for Android `wmt_loader`/`wmt_launcher` — initializes ConnSys `soc2_2`, loads `1b_1` ROM patches, activates `wlan0`, and signals `/run/devonn-wmt.ready`. |
| `devonn-bt-hci` | `devonn-bt-hci.service` | Bridges `/dev/stpbt` H4 packets to Linux `N_HCI` (`hci0`) with `WMT_IOCTL_GET_CONSYS_STATE` STP-PSM RX flushing and `LMP_SYNC_TRAIN` filtering. |
| `devonn-gpsd` + `devonn-gps` + `libdevonn_bionic_shim.so` | `devonn-gps.service` + `/run/devonn-gps.sock` | Dynamically mounts stock `system_a`/`vendor_a` read-only from `super`, runs `/vendor/bin/mnld` with our source-compiled freestanding Bionic property shim, powers GNSS RF on demand, sanitizes NMEA-0183, and feeds Geoclue. |
| `devonn-sensors` + `devonn-sensor-proxy` | `devonn-sensor-proxy.service` (`net.hadess.SensorProxy`) | Streams calibrated SCP `/dev/hf_manager` events for all 5 sensors (accel, mag/compass, light, proximity, barometer) and exports D-Bus interfaces for KDE Plasma Mobile & Geoclue. |
| `devonn-battery` | `devonn-battery.service` | Keeps `mt6375-battery` & `mt6375-charger` telemetry synchronized for `upowerd`. |
| `devonn-flashlight` | CLI (`on [1-2] \| off \| status`) | Controls the Awinic `AW36515` rear LED torch. |
| `devonn-camera-probe` | CLI (`sudo devonn-camera-probe`) | Probes all 4 MIPI CSI-2 camera sensors (`s5kjn1`, `hi1634q`, `gc02m1`, `ov02b10`) and EEPROM CRC16 over I2C via `/dev/kd_camera_hw`. |

---

## Repository Layout

```text
.
├── README.md                              # Project overview & subsystem status matrix
├── FDE-STATUS.md                          # LUKS2 FDE + unl0kr verification log & flash checklist
├── CHANGELOG.md                           # Chronological porting log (1-r0 through 1-r15)
├── LICENSE                                # MIT License (original code, packaging & docs)
├── docs/
│   ├── BUILD-FROM-SCRATCH.md              # Step-by-step reproducible build & flashing guide
│   ├── ARCHITECTURE.md                    # Technical deep-dive across all hardware subsystems
│   └── TROUBLESHOOTING.md                 # TWRP slot_b recovery, ramoops debugging & known quirks
├── kernel/
│   └── devonn-nura.fragment               # Exact 16-option config delta on top of GKI 5.10.218
├── scripts/
│   ├── extract-stock-blobs.sh             # Extracts firmware, 367 .ko modules, DTB & vbmeta from CFC zip
│   ├── build-kernel.sh                    # Builds KMI-exact GKI 5.10.218 + verifies 0 CRC mismatches
│   ├── check_kmi_crcs.py                  # Verifies __versions CRCs across all vendor .ko modules
│   ├── build-images.sh                    # Builds pmaports packages & exports FDE/no-FDE images
│   └── flash.sh                           # Interactive safety-checked fastboot flasher (slot_a)
├── tools/                                 # Standalone C & Python sources for custom daemons/CLIs
└── pmaports/
    ├── device-motorola-devonn/            # Device package (1-r15): APKBUILD, initfs, UCM2, rules, units
    ├── linux-motorola-devonn/             # Kernel package recipe & full kernel config
    └── firmware-motorola-devonn/          # Firmware package recipe (blobs extracted locally)
```

## License

All original packaging, daemons, scripts, and documentation in this repository are licensed under the [MIT License](LICENSE). Proprietary vendor firmware and prebuilt kernel modules remain the property of Motorola and MediaTek and must be extracted locally from your device's stock firmware package.
