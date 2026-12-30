/*
 * devonn-wmt-init: Native Linux MediaTek ConnSys (MT6855 / soc2_2) WMT initializer & daemon
 * Replaces proprietary Android Bionic wmt_loader + wmt_launcher + WIFI_write trigger.
 * Powers on ConnSys MCU, services /dev/stpwmt ROM patch requests (MCU, BT, Wi-Fi),
 * loads/reloads Gen4m Wi-Fi if needed, and enables wlan0 via /dev/wmtWifi.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

/* /dev/wmtdetect ioctls (magic 'w' = 0x77) */
#define WMT_DETECT_MAGIC 'w'
#define COMBO_IOCTL_SET_CHIP_ID         _IOW(WMT_DETECT_MAGIC, 1, int)
#define COMBO_IOCTL_GET_SOC_CHIP_ID     _IOR(WMT_DETECT_MAGIC, 3, int)
#define COMBO_IOCTL_DO_MODULE_INIT      _IOR(WMT_DETECT_MAGIC, 4, int)
#define COMBO_IOCTL_EXT_DETECT          _IOR(WMT_DETECT_MAGIC, 5, int)
#define COMBO_IOCTL_DO_SDIO_AUDOK       _IOR(WMT_DETECT_MAGIC, 6, int)
#define COMBO_IOCTL_GET_ADIE_CHIP_ID    _IOR(WMT_DETECT_MAGIC, 9, int)
#define COMBO_IOCTL_CONNSYS_SOC_HW_INIT _IOR(WMT_DETECT_MAGIC, 10, int)

/* /dev/stpwmt ioctls (magic 0xa0) */
#define WMT_IOC_MAGIC 0xa0
#define WMT_IOCTL_SET_PATCH_NAME    _IOW(WMT_IOC_MAGIC, 4, char *)
#define WMT_IOCTL_SET_STP_MODE      _IOW(WMT_IOC_MAGIC, 5, int)
#define WMT_IOCTL_FUNC_ONOFF_CTRL   _IOW(WMT_IOC_MAGIC, 6, int)
#define WMT_IOCTL_LPBK_POWER_CTRL   _IOW(WMT_IOC_MAGIC, 7, int)
#define WMT_IOCTL_GET_CHIP_INFO     _IOR(WMT_IOC_MAGIC, 12, int)
#define WMT_IOCTL_SET_LAUNCHER_KILL _IOW(WMT_IOC_MAGIC, 13, int)
#define WMT_IOCTL_SET_PATCH_NUM     _IOW(WMT_IOC_MAGIC, 14, int)
#define WMT_IOCTL_WMT_CFG_NAME      _IOWR(WMT_IOC_MAGIC, 21, char *)
#define WMT_IOCTL_WMT_QUERY_CHIP_ID _IOR(WMT_IOC_MAGIC, 22, int)
#define WMT_IOCTL_SET_CHIP_ID        _IOW(WMT_IOC_MAGIC, 23, int)
#define WMT_IOCTL_SET_ROM_PATCH_INFO _IOW(WMT_IOC_MAGIC, 31, char *)

struct wmt_rom_patch_info {
	uint32_t type;
	uint8_t addresse[4];
	char patch_name[256];
};

static int g_stpwmt_fd = -1;
static int g_chip_id = 0x6855;
static int g_adie_id = 0x6631;
static const char *g_fw_dir = "/usr/lib/firmware";

static int run_wmt_loader(void) {
	struct stat st;
	if (stat("/dev/stpwmt", &st) == 0) {
		printf("[wmt] /dev/stpwmt already exists, skipping wmtdetect stage\n");
		return 0;
	}

	int fd = open("/dev/wmtdetect", O_RDWR | O_NOCTTY);
	if (fd < 0) {
		perror("[wmt] open /dev/wmtdetect");
		return -1;
	}

	int r = ioctl(fd, COMBO_IOCTL_CONNSYS_SOC_HW_INIT, 0);
	printf("[wmt] CONNSYS_SOC_HW_INIT -> %d\n", r);

	int chip = ioctl(fd, COMBO_IOCTL_DO_SDIO_AUDOK, 0);
	if (chip < 0)
		chip = ioctl(fd, COMBO_IOCTL_GET_SOC_CHIP_ID, 0);
	if (chip > 0)
		g_chip_id = chip;
	printf("[wmt] detected SoC chip_id = 0x%04x\n", g_chip_id);

	ioctl(fd, COMBO_IOCTL_SET_CHIP_ID, g_chip_id);
	ioctl(fd, COMBO_IOCTL_EXT_DETECT, g_chip_id);
	r = ioctl(fd, COMBO_IOCTL_DO_MODULE_INIT, g_chip_id);
	printf("[wmt] DO_MODULE_INIT(0x%04x) -> %d\n", g_chip_id, r);

	int adie = ioctl(fd, COMBO_IOCTL_GET_ADIE_CHIP_ID, 0);
	if (adie > 0)
		g_adie_id = adie;
	printf("[wmt] detected A-die chip_id = 0x%04x\n", g_adie_id);

	close(fd);
	return 0;
}

static int handle_srh_rom_patch(void) {
	int chip = ioctl(g_stpwmt_fd, WMT_IOCTL_GET_CHIP_INFO, 0);
	if (chip > 0)
		g_chip_id = chip;
	int fw_ver = ioctl(g_stpwmt_fd, WMT_IOCTL_GET_CHIP_INFO, 2);
	const char *prefix = "soc2_2_ram";
	const char *adie_sub = (g_adie_id == 0x6635) ? "1c_1" : "1b_1";

	printf("[wmt] srh_rom_patch: chip=0x%04x adie=0x%04x fw_ver=0x%04x prefix=%s sub=%s\n",
	       g_chip_id, g_adie_id, fw_ver, prefix, adie_sub);

	DIR *dir = opendir(g_fw_dir);
	if (!dir) {
		perror("[wmt] opendir firmware");
		return -1;
	}

	int loaded = 0;
	struct dirent *de;
	while ((de = readdir(dir)) != NULL) {
		if (strncmp(de->d_name, prefix, strlen(prefix)) != 0)
			continue;
		if (!strstr(de->d_name, adie_sub))
			continue;

		char fullpath[512];
		snprintf(fullpath, sizeof(fullpath), "%s/%s", g_fw_dir, de->d_name);
		int pfd = open(fullpath, O_RDONLY);
		if (pfd < 0)
			continue;

		uint8_t hdr[32];
		if (read(pfd, hdr, sizeof(hdr)) != (ssize_t)sizeof(hdr)) {
			close(pfd);
			continue;
		}
		close(pfd);

		uint16_t patch_ver = ((uint16_t)hdr[22] << 8) | hdr[23];
		if (fw_ver >= 0 && ((patch_ver & 0xff) != (fw_ver & 0xff))) {
			printf("[wmt] skipping %s: patch_ver=0x%04x != fw_ver=0x%04x\n",
			       de->d_name, patch_ver, fw_ver);
			continue;
		}

		uint8_t *info = &hdr[24];
		if ((info[3] & 0xf0) == 0 || info[7] > 5)
			continue;

		struct wmt_rom_patch_info pinfo;
		memset(&pinfo, 0, sizeof(pinfo));
		pinfo.type = info[7];
		pinfo.addresse[0] = 0;
		pinfo.addresse[1] = info[1];
		pinfo.addresse[2] = info[2];
		pinfo.addresse[3] = info[3];
		snprintf(pinfo.patch_name, sizeof(pinfo.patch_name), "%s", de->d_name);

		int r = ioctl(g_stpwmt_fd, WMT_IOCTL_SET_ROM_PATCH_INFO, &pinfo);
		printf("[wmt] SET_ROM_PATCH_INFO(%s, type=%u) -> %d\n",
		       pinfo.patch_name, pinfo.type, r);
		if (r == 0)
			loaded++;
	}
	closedir(dir);
	return loaded > 0 ? 0 : -1;
}

static void enable_wifi_netdev(void) {
	struct stat st;
	/* Ensure wmt_chrdev_wifi and wlan_drv_gen4m_6855 registered after WMT init */
	if (stat("/dev/wmtWifi", &st) != 0) {
		system("/sbin/modprobe wmt_chrdev_wifi 2>/dev/null; /sbin/modprobe wlan_drv_gen4m_6855 2>/dev/null");
		usleep(300000);
	}

	int wfd = open("/dev/wmtWifi", O_WRONLY | O_NOCTTY);
	if (wfd >= 0) {
		ssize_t n = write(wfd, "1", 1);
		printf("[wmt] wrote '1' to /dev/wmtWifi -> %zd (errno=%d)\n", n, n < 0 ? errno : 0);
		close(wfd);
		usleep(500000);
	}

	if (stat("/sys/class/net/wlan0", &st) != 0) {
		printf("[wmt] wlan0 not yet registered; reloading wlan_drv_gen4m_6855 after WMT ready\n");
		system("/sbin/rmmod wlan_drv_gen4m_6855 2>/dev/null; /sbin/rmmod wmt_chrdev_wifi 2>/dev/null; "
		       "/sbin/modprobe wmt_chrdev_wifi && /sbin/modprobe wlan_drv_gen4m_6855");
		usleep(500000);
		wfd = open("/dev/wmtWifi", O_WRONLY | O_NOCTTY);
		if (wfd >= 0) {
			ssize_t n = write(wfd, "1", 1);
			printf("[wmt] post-reload wrote '1' to /dev/wmtWifi -> %zd\n", n);
			close(wfd);
			usleep(500000);
		}
	}

	if (stat("/sys/class/net/wlan0", &st) != 0) {
		wfd = open("/dev/wmtWifi", O_WRONLY | O_NOCTTY);
		if (wfd >= 0) {
			ssize_t n = write(wfd, "S", 1);
			printf("[wmt] wrote 'S' to /dev/wmtWifi -> %zd\n", n);
			close(wfd);
		}
	} else {
		printf("[wmt] wlan0 is UP and registered!\n");
	}
	fflush(stdout);
}

static void *power_on_thread(void *arg) {
	(void)arg;
	usleep(100000);
	for (int attempt = 0; attempt < 10; attempt++) {
		printf("[wmt] LPBK_POWER_CTRL(1) attempt %d...\n", attempt + 1);
		fflush(stdout);
		int r = ioctl(g_stpwmt_fd, WMT_IOCTL_LPBK_POWER_CTRL, 1);
		printf("[wmt] LPBK_POWER_CTRL(1) -> %d\n", r);
		fflush(stdout);
		if (r == 0) {
			enable_wifi_netdev();
			/* Allow Wi-Fi firmware boot / chip settlement before signaling BT ready */
			sleep(1);
			FILE *rf = fopen("/run/devonn-wmt.ready", "w");
			if (rf) {
				fprintf(rf, "0x%04x 0x%04x\n", g_chip_id, g_adie_id);
				fclose(rf);
			}
			return NULL;
		}
		ioctl(g_stpwmt_fd, WMT_IOCTL_LPBK_POWER_CTRL, 0);
		sleep(1);
	}
	return NULL;
}

int main(int argc, char **argv) {
	if (argc > 1)
		g_fw_dir = argv[1];

	setvbuf(stdout, NULL, _IOLBF, 0);
	setvbuf(stderr, NULL, _IOLBF, 0);
	unlink("/run/devonn-wmt.ready");

	if (run_wmt_loader() < 0)
		return 1;

	for (int i = 0; i < 20; i++) {
		g_stpwmt_fd = open("/dev/stpwmt", O_RDWR | O_NOCTTY);
		if (g_stpwmt_fd >= 0)
			break;
		usleep(100000);
	}
	if (g_stpwmt_fd < 0) {
		perror("[wmt] open /dev/stpwmt");
		return 1;
	}

	int qchip = ioctl(g_stpwmt_fd, WMT_IOCTL_WMT_QUERY_CHIP_ID, 0);
	if (qchip > 0)
		g_chip_id = qchip;
	printf("[wmt] opened /dev/stpwmt (fd=%d), chip_id=0x%04x\n", g_stpwmt_fd, g_chip_id);

	ioctl(g_stpwmt_fd, WMT_IOCTL_SET_CHIP_ID, g_chip_id);

	char cfg_name[256];
	memset(cfg_name, 0, sizeof(cfg_name));
	strncpy(cfg_name, "WMT_SOC.cfg", sizeof(cfg_name) - 1);
	int r = ioctl(g_stpwmt_fd, WMT_IOCTL_WMT_CFG_NAME, cfg_name);
	printf("[wmt] WMT_CFG_NAME(%s) -> %d\n", cfg_name, r);

	/* Default SoC mode: baud=0, fm_mode=2 (I2S) in bits [7:4], stp_mode=3 (BTIF) in bits [3:0] -> 0x23 */
	int stp_arg = (2 << 4) | 3;
	r = ioctl(g_stpwmt_fd, WMT_IOCTL_SET_STP_MODE, stp_arg);
	printf("[wmt] SET_STP_MODE(0x%x) -> %d\n", stp_arg, r);

	ioctl(g_stpwmt_fd, WMT_IOCTL_SET_LAUNCHER_KILL, 0);

	pthread_t tid;
	pthread_create(&tid, NULL, power_on_thread, NULL);
	pthread_detach(tid);

	struct pollfd pfd = { .fd = g_stpwmt_fd, .events = POLLIN };
	while (1) {
		int pr = poll(&pfd, 1, -1);
		if (pr < 0) {
			if (errno == EINTR)
				continue;
			perror("[wmt] poll /dev/stpwmt");
			break;
		}
		if (pfd.revents & POLLIN) {
			char cmd[256];
			memset(cmd, 0, sizeof(cmd));
			ssize_t n = read(g_stpwmt_fd, cmd, sizeof(cmd) - 1);
			if (n <= 0)
				continue;
			printf("[wmt] kernel request: '%s'\n", cmd);

			int rc = 1;
			if (strncmp(cmd, "srh_rom_patch", 13) == 0)
				rc = handle_srh_rom_patch();
			else if (strncmp(cmd, "srh_patch", 9) == 0)
				rc = handle_srh_rom_patch();

			char resp[64];
			if (rc == 0)
				snprintf(resp, sizeof(resp), "ok");
			else if (rc == 1)
				snprintf(resp, sizeof(resp), "cmd not found");
			else
				snprintf(resp, sizeof(resp), "resp_%d", rc);

			ssize_t wn = write(g_stpwmt_fd, resp, strlen(resp));
			printf("[wmt] replied '%s' (%zd bytes)\n", resp, wn);
		}
	}

	close(g_stpwmt_fd);
	return 0;
}
