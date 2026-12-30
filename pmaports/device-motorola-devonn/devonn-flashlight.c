/*
 * devonn-flashlight: Control MediaTek AW36515 camera flash / torch
 * Supports /sys/class/flashlight_core/flashlight/flashlight_torch and /dev/flashlight
 * Usage: devonn-flashlight <on|off> [duty 1-6]
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define FLASHLIGHT_MAGIC 'S'
#define FLASH_IOC_SET_TIME_OUT_TIME_MS _IOW(FLASHLIGHT_MAGIC, 100, struct flashlight_user_arg)
#define FLASH_IOC_SET_DUTY             _IOW(FLASHLIGHT_MAGIC, 110, struct flashlight_user_arg)
#define FLASH_IOC_SET_ONOFF            _IOW(FLASHLIGHT_MAGIC, 115, struct flashlight_user_arg)

struct flashlight_user_arg {
	int type_id;
	int ct_id;
	int arg;
};

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "Usage: %s <on|off> [duty 1-6]\n", argv[0]);
		return 1;
	}
	int on = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
	int duty = (argc > 2) ? atoi(argv[2]) : 2;
	if (duty < 1) duty = 1;
	if (duty > 6) duty = 6;

	/* Preferred path: MediaTek flashlight_core sysfs (TYPE=0 CT=0 PART=0 STATUS=0/1) */
	FILE *f = fopen("/sys/class/flashlight_core/flashlight/flashlight_torch", "w");
	if (f) {
		if (fprintf(f, "0 0 0 %d\n", on ? 1 : 0) > 0 && fflush(f) == 0) {
			fclose(f);
			printf("Flashlight torch: %s\n", on ? "ON" : "OFF");
			return 0;
		}
		fclose(f);
	}

	/* Fallback: /dev/flashlight ioctl (0-indexed type_id=0, ct_id=0 on devonn AW36515) */
	int fd = open("/dev/flashlight", O_RDWR);
	if (fd < 0) {
		perror("open /dev/flashlight");
		return 1;
	}

	struct flashlight_user_arg arg = { .type_id = 0, .ct_id = 0, .arg = 0 };
	ioctl(fd, FLASH_IOC_SET_TIME_OUT_TIME_MS, &arg);
	if (on) {
		arg.arg = duty;
		ioctl(fd, FLASH_IOC_SET_DUTY, &arg);
	}
	arg.arg = on ? 1 : 0;
	if (ioctl(fd, FLASH_IOC_SET_ONOFF, &arg) < 0) {
		perror("ioctl FLASH_IOC_SET_ONOFF");
		close(fd);
		return 1;
	}
	printf("Flashlight set via /dev/flashlight: %s (duty=%d)\n", on ? "ON" : "OFF", duty);
	close(fd);
	return 0;
}
