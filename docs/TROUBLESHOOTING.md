# Troubleshooting & Recovery (`motorola-devonn`)

## 1. Recovery via `slot_b` (TWRP)

All flashing instructions target **`slot_a`** (`boot_a`, `vendor_boot_a`, `vbmeta_a`) plus `userdata`, leaving **`slot_b`** untouched with TWRP recovery.

To enter TWRP at any time:
1. Hold **Volume Down + Power** to enter fastboot bootloader.
2. Switch active slot to `b`:
   ```bash
   fastboot set_active b
   ```
3. Use the volume keys to highlight **Recovery Mode** and press **Power**.
4. When done, switch back to `slot_a` in fastboot (`fastboot set_active a`).

---

## 2. Debugging Early Boot Crashes (`ramoops` / `pstore`)

Kernel cmdline ([kernel-cmdline.conf](../pmaports/device-motorola-devonn/kernel-cmdline.conf)) configures persistent RAM logging at `0x48090000` (`0xe0000` bytes: `console` 256 KB + `pmsg` 64 KB), and `initfs-hook.sh` mirrors milestone messages to `/dev/pmsg0`.

If a boot fails and you reboot into TWRP on `slot_b`:
```bash
adb shell ls -la /sys/fs/pstore/
adb pull /sys/fs/pstore/console-ramoops-0
adb pull /sys/fs/pstore/pmsg-ramoops-0
```

---

## 3. Common Issues & Solutions

### Do NOT Load Blacklisted ISP DMA or PowerVR Kernel Modules
[devonn-blacklist.conf](../pmaports/device-motorola-devonn/devonn-blacklist.conf) intentionally blacklists:
- `camera_isp`, `camera_dip_isp6s`, `camera_fdvt_isp51`, `camera_wpe_isp6s`, `camera_mfb_isp6s`, `camera_rsc_isp60` — probing these without Android's `camerahalserver` / Trustonic MTEE triggers a hardware watchdog reset.
- `pvrsrvkm_mt6855_sec` — proprietary PowerVR kernel module without open-source Mesa userspace.
- `clk_disable_unused`, `mtk_pm_domain_disable_unused` — prematurely power-gates clocks/domains used by deferred modules.

### `pmbootstrap build` Fails with `cc: fatal error: cannot execute 'cc1'`
Crossdirect can break native C builds in `device-motorola-devonn`. Always pass `--no-cross` **before** the subcommand:
```bash
pmbootstrap -y --no-cross build --force device-motorola-devonn
```

### `pmbootstrap install --fde` Fails on Upstream Alpine Edge Transitions
Because `systemd-edge` tracks Alpine Edge, upstream packages (e.g., `qt6-qttools` during an LLVM bump) can briefly have missing `.so` providers while Alpine's `aarch64` builders catch up.
- Run `pmbootstrap update` and retry after Alpine's builders finish, **or**
- If you previously built an image and have the older `.apk` files in `~/.local/var/pmbootstrap/cache_apk_aarch64/`, copy them into `~/.local/var/pmbootstrap/packages/edge/aarch64/` and run `pmbootstrap index`.

### `devonn-gpsd` Fails to Start
Verify that:
1. `devonn-wmt.service` is active (`/run/devonn-wmt.ready` and `/dev/stpgps` exist).
2. Stock Android's `super` partition (`/dev/disk/by-partlabel/super`) is still intact (not wiped).
3. Check logs:
   ```bash
   journalctl -u devonn-gps.service -n 40 --no-pager
   devonn-gps status
   ```

### No Audio After Cold Boot
Verify `/usr/lib/systemd/user/service.d/10-devonn-gki.conf` is installed (part of `device-motorola-devonn` `1-r14+`) so WirePlumber's seccomp filter does not block ALSA mixer probing on GKI 5.10:
```bash
systemctl --user status wireplumber pipewire
XDG_RUNTIME_DIR=/run/user/10000 wpctl status
```

### USB Networking (`172.16.42.1`) Not Appearing on Host
1. Confirm `dummy_udc.0` was unbound (`ls /sys/class/udc/` should show only `musb-hdrc`).
2. Check host network interface (`ip link` for a `usb0` / `enx*` `cdc_ncm` interface) and request DHCP or assign `172.16.42.2/24`.
3. On the phone, verify `cat /sys/class/udc/musb-hdrc/state` is `configured`; if stuck in `not attached`, `echo 3 | sudo tee /sys/bus/platform/devices/musb-hdrc/cmode` forces device mode.
