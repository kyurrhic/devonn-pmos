#!/bin/sh
# Early initramfs hook for Motorola Moto G Power 5G 2023 (devonn / MT6855)
# 1. Unbind GKI dummy_udc.0 so musb-hdrc is the sole UDC in both initfs & rootfs
# 2. Load mtk_wdt first so TOPRGU hardware watchdog is actively pinged
# 3. Sequentially modprobe initramfs.load in strict hardware-verified order
#    (while /etc/modprobe.d/00-devonn-initfs.conf blocks udevd race conditions)
# 4. Lift the temporary initfs blacklist, settle udev, light up display + splash
# 5. Wait for musb-hdrc & UFS (/dev/sdc75), activate USB gadget + unudhcpd

log_msg() {
	if [ -w /dev/pmsg0 ]; then
		printf 'DEVONN: %s\n' "$*" > /dev/pmsg0 2>/dev/null || true
	fi
	if [ -w /dev/kmsg ]; then
		printf '<6>DEVONN: %s\n' "$*" > /dev/kmsg 2>/dev/null || true
	fi
}

log_msg "=== INITFS HOOK r14 START ==="

# Unbind dummy_udc.0 / dummy_hcd.0 so only real musb-hdrc exists in /sys/class/udc
echo "dummy_udc.0" > /sys/bus/platform/drivers/dummy_udc/unbind 2>/dev/null || true
echo "dummy_hcd.0" > /sys/bus/platform/drivers/dummy_hcd/unbind 2>/dev/null || true

# Ensure hardware watchdog driver is loaded immediately
modprobe mtk_wdt 2>/dev/null && log_msg "mtk_wdt ready" || log_msg "WARN: mtk_wdt failed"

LOAD_FILE="/usr/lib/modules/initramfs.load"
[ -e "$LOAD_FILE" ] || LOAD_FILE="/lib/modules/initramfs.load"

if [ -e "$LOAD_FILE" ]; then
	count=0
	while IFS= read -r mod; do
		case "$mod" in
			""|\#*) continue ;;
		esac
		if modprobe "$mod" 2>/dev/null; then
			count=$((count + 1))
			case "$mod" in
				clk-bringup|mt6369-regulator|mediatek-drm|musb_main|ufs-mediatek-mod|extcon-mtk-usb|chipone_tddi_fhd_mmi|mt6375-battery|nvmem-mt635x-efuse|tinysys-scmi|sspm_v3)
					log_msg "milestone ok ($count): $mod"
					;;
			esac
		else
			log_msg "modprobe FAILED: $mod"
		fi
	done < "$LOAD_FILE"
	log_msg "Sequential load complete: $count modules"
else
	log_msg "ERROR: initramfs.load not found"
fi

# Remove temporary initramfs udev auto-load block and settle deferred probes
rm -f /etc/modprobe.d/00-devonn-initfs.conf
if command -v udevadm >/dev/null 2>&1; then
	udevadm control --reload 2>/dev/null || true
	udevadm trigger --type=devices --action=add 2>/dev/null || true
	udevadm settle --timeout=5 2>/dev/null || true
fi

# Source initramfs helper functions for splash & USB networking
. /usr/share/misc/source_deviceinfo 2>/dev/null || true
. /init_functions.sh 2>/dev/null || true
. /init_functions_2nd.sh 2>/dev/null || true

# Turn on display backlight if DRM/backlight is ready
if [ -w /sys/class/backlight/aw99703-bl/brightness ]; then
	cur_bl=$(cat /sys/class/backlight/aw99703-bl/brightness 2>/dev/null || echo 0)
	if [ "${cur_bl:-0}" -lt 100 ] 2>/dev/null; then
		echo 1400 > /sys/class/backlight/aw99703-bl/brightness 2>/dev/null || true
	fi
fi
if [ -e /dev/dri/card0 ] && [ "${nosplash:-n}" != "y" ]; then
	splash_start 2>/dev/null || true
	splash_set_message "Loading Nura..." 2>/dev/null || true
fi

# Wait up to 10s for musb-hdrc UDC and UFS userdata (/dev/sdc75)
i=0
while [ "$i" -lt 20 ]; do
	[ -e /sys/class/udc/musb-hdrc ] && [ -e /dev/sdc75 ] && break
	sleep 0.5
	i=$((i + 1))
done

log_msg "Wait(${i}): UDC=[$(ls /sys/class/udc 2>/dev/null | tr '\n' ' ')] DRI=[$(ls /dev/dri 2>/dev/null | tr '\n' ' ')] SDC75=$(ls /dev/sdc75 2>/dev/null || echo missing)"

# Bring up USB networking on musb-hdrc
if [ -e /sys/class/udc/musb-hdrc ]; then
	if [ -e /sys/kernel/config/usb_gadget/g1/UDC ]; then
		echo "" > /sys/kernel/config/usb_gadget/g1/UDC 2>/dev/null || true
		echo "musb-hdrc" > /sys/kernel/config/usb_gadget/g1/UDC 2>/dev/null || log_msg "WARN: g1/UDC bind failed"
	else
		rm -f /tmp/_setup_usb_network
		setup_usb_network 2>/dev/null || true
	fi
	sleep 1
	udc_state=$(cat /sys/class/udc/musb-hdrc/state 2>/dev/null || echo unknown)
	ext_state=$(cat /sys/class/extcon/extcon0/state 2>/dev/null | tr '\n' ' ')
	log_msg "Before cmode check: udc_state=$udc_state extcon0=[$ext_state]"
	# If cable is plugged in (or extcon hasn't notified yet) and UDC is not attached,
	# force MUSB_DR_OPERATION_DEVICE (3) via MediaTek cmode sysfs attribute
	if [ "$udc_state" = "not attached" ] && [ -w /sys/bus/platform/devices/musb-hdrc/cmode ]; then
		echo 3 > /sys/bus/platform/devices/musb-hdrc/cmode 2>/dev/null || true
		sleep 1
		udc_state=$(cat /sys/class/udc/musb-hdrc/state 2>/dev/null || echo unknown)
		log_msg "After cmode=3: udc_state=$udc_state"
	fi
	start_unudhcpd 2>/dev/null || true
fi

log_msg "=== INITFS HOOK r14 END ==="
