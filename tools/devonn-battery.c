/*
 * devonn-battery.c - Battery SoC daemon for Motorola Moto G Power 5G 2023 (devonn)
 *
 * MediaTek's mt6375-battery driver reports POWER_SUPPLY_CAPACITY=-1 (which UPower
 * treats as 0% -> critical-action: Sleep) unless Android's proprietary fuelgauged
 * daemon updates gm->ui_soc / UI_SOC.
 *
 * This daemon computes real battery State-of-Charge (1..100%) using Motorola devonn's
 * 25C Li-ion OCV + internal-resistance profile from the device tree combined with
 * coulomb integration of current_now, and updates the kernel's UI_SOC sysfs node so
 * /sys/class/power_supply/battery/capacity and UPower report accurate battery %.
 */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* 21-point OCV table (mV) at 5% SoC steps (100% down to 0%) extracted from
 * Motorola devonn active.dtb (mtk_gauge battery0_profile_t1, 5000 mAh 4.45V cell)
 */
static const struct {
	int soc;
	int ocv_mv;
} ocv_table[] = {
	{ 100, 4438 },
	{  95, 4387 },
	{  90, 4334 },
	{  85, 4272 },
	{  80, 4208 },
	{  75, 4145 },
	{  70, 4086 },
	{  65, 4031 },
	{  60, 3975 },
	{  55, 3915 },
	{  50, 3868 },
	{  45, 3838 },
	{  40, 3814 },
	{  35, 3795 },
	{  30, 3777 },
	{  25, 3754 },
	{  20, 3728 },
	{  15, 3703 },
	{  10, 3684 },
	{   5, 3610 },
	{   0, 3400 },
};

static long read_sysfs_long(const char *path, long def_val)
{
	char buf[64];
	int fd = open(path, O_RDONLY);
	if (fd < 0)
		return def_val;
	ssize_t n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return def_val;
	buf[n] = '\0';
	return strtol(buf, NULL, 10);
}

static int write_sysfs_int(const char *path, int val)
{
	char buf[32];
	int fd = open(path, O_WRONLY);
	if (fd < 0)
		return -1;
	int len = snprintf(buf, sizeof(buf), "%d\n", val);
	ssize_t n = write(fd, buf, len);
	close(fd);
	return (n == len) ? 0 : -1;
}

static int find_ui_soc_path(char *out, size_t out_sz)
{
	const char *candidates[] = {
		"/sys/devices/platform/11b20000.i2c/i2c-5/5-0034/11b20000.i2c:mt6375@34:mtk_gauge/UI_SOC",
		"/sys/devices/platform/soc/11b20000.i2c/i2c-5/5-0034/11b20000.i2c:mt6375@34:mtk_gauge/UI_SOC",
		"/sys/bus/platform/drivers/mt6375-gauge/11b20000.i2c:mt6375@34:mtk_gauge/UI_SOC",
		NULL
	};
	for (int i = 0; candidates[i]; i++) {
		if (access(candidates[i], W_OK) == 0) {
			snprintf(out, out_sz, "%s", candidates[i]);
			return 0;
		}
	}
	return -1;
}

static double ocv_to_soc(double ocv_mv)
{
	const int n = (int)(sizeof(ocv_table) / sizeof(ocv_table[0]));
	if (ocv_mv >= ocv_table[0].ocv_mv)
		return 100.0;
	if (ocv_mv <= ocv_table[n - 1].ocv_mv)
		return 1.0;
	for (int i = 0; i < n - 1; i++) {
		if (ocv_mv <= ocv_table[i].ocv_mv && ocv_mv >= ocv_table[i + 1].ocv_mv) {
			double frac = (ocv_mv - ocv_table[i + 1].ocv_mv) /
				      (double)(ocv_table[i].ocv_mv - ocv_table[i + 1].ocv_mv);
			return ocv_table[i + 1].soc + frac * (ocv_table[i].soc - ocv_table[i + 1].soc);
		}
	}
	return 50.0;
}

int main(int argc, char **argv)
{
	int oneshot = (argc > 1 && strcmp(argv[1], "--oneshot") == 0);
	char ui_soc_path[256];

	for (int retry = 0; retry < 20; retry++) {
		if (find_ui_soc_path(ui_soc_path, sizeof(ui_soc_path)) == 0)
			break;
		if (retry == 19) {
			fprintf(stderr, "devonn-battery: UI_SOC sysfs node not found\n");
			return 1;
		}
		usleep(500000);
	}

	double soc = -1.0;
	struct timespec last_ts;
	clock_gettime(CLOCK_MONOTONIC, &last_ts);

	while (1) {
		long v_uv = read_sysfs_long("/sys/class/power_supply/battery/voltage_now", 4000000);
		long i_ua = read_sysfs_long("/sys/class/power_supply/battery/current_now", 0);

		double v_mv = v_uv / 1000.0;
		double i_ma = i_ua / 1000.0;

		/* Compensate terminal voltage for internal + path resistance (~160 mOhm) */
		double ocv_mv = v_mv - (i_ma * 0.16);
		double target_soc = ocv_to_soc(ocv_mv);

		struct timespec now_ts;
		clock_gettime(CLOCK_MONOTONIC, &now_ts);
		double dt = (now_ts.tv_sec - last_ts.tv_sec) +
			    (now_ts.tv_nsec - last_ts.tv_nsec) / 1e9;
		last_ts = now_ts;

		if (soc < 0.0) {
			soc = target_soc;
		} else {
			/* Coulomb integration over 5000 mAh nominal capacity + gentle OCV convergence */
			double d_soc_coulomb = (i_ma * (dt / 3600.0) / 5000.0) * 100.0;
			soc += d_soc_coulomb;
			soc = 0.90 * soc + 0.10 * target_soc;
		}

		if (soc < 1.0)
			soc = 1.0;
		if (soc > 100.0)
			soc = 100.0;

		int ui_soc = (int)(soc + 0.5);
		write_sysfs_int(ui_soc_path, ui_soc);

		if (oneshot) {
			printf("devonn-battery: V=%.1fmV I=%.1fmA OCV=%.1fmV -> UI_SOC=%d%%\n",
			       v_mv, i_ma, ocv_mv, ui_soc);
			return 0;
		}
		sleep(15);
	}
	return 0;
}
