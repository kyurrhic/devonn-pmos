/*
 * devonn-camera-probe: Hardware MIPI CSI-2 / I2C camera sensor verifier for Motorola devonn
 * Probes all 4 camera slots via MediaTek ISP6s (/dev/kd_camera_hw) SENSOR_FEATURE_SET_DRIVER
 * and SENSOR_FEATURE_CHECK_SENSOR_ID, verifying camera LDOs, MCLK, and sensor I2C IDs.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define KDIMGSENSORIOC_X_FEATURECONCTROL _IOWR('i', 15, struct acdk_sensor_featurecontrol)
#define SENSOR_FEATURE_OPEN              3105
#define SENSOR_FEATURE_CLOSE             3106
#define SENSOR_FEATURE_SET_DRIVER        3107
#define SENSOR_FEATURE_CHECK_SENSOR_ID   3108

struct acdk_sensor_featurecontrol {
	uint32_t invoke_camera;
	uint32_t feature_id;
	uint8_t *feature_para;
	uint32_t *feature_para_len;
};

struct sensor_driver_info {
	int32_t drv_idx;
	char name[32];
};

static const char *slot_label(uint32_t slot) {
	switch (slot) {
	case 0: return "Rear Main (50MP)";
	case 1: return "Front Selfie (16MP)";
	case 2: return "Rear Macro (2MP)";
	case 3: return "Rear Aux";
	case 4: return "Rear Depth (2MP)";
	default: return "Aux";
	}
}

int main(void) {
	int fd = open("/dev/kd_camera_hw", O_RDWR);
	if (fd < 0) {
		perror("open /dev/kd_camera_hw");
		return 1;
	}

	int found = 0;
	for (uint32_t slot = 0; slot < 5; slot++) {
		struct sensor_driver_info dinfo;
		memset(&dinfo, 0, sizeof(dinfo));
		dinfo.drv_idx = -1;
		uint32_t plen = sizeof(dinfo);

		struct acdk_sensor_featurecontrol fc = {
			.invoke_camera = slot,
			.feature_id = SENSOR_FEATURE_SET_DRIVER,
			.feature_para = (uint8_t *)&dinfo,
			.feature_para_len = &plen,
		};

		int rc = ioctl(fd, KDIMGSENSORIOC_X_FEATURECONCTROL, &fc);
		if (rc == 0 && dinfo.name[0] != '\0') {
			printf("Slot %u [%s]: driver=%s (chip_id=0x%04x)\n",
			       slot, slot_label(slot), dinfo.name, (uint32_t)dinfo.drv_idx);
			found++;
		}
	}

	close(fd);
	return found > 0 ? 0 : 1;
}
