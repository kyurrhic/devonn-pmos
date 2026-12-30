/*
 * devonn-sensors: Native Linux reader for MediaTek SCP Sensor Hub (/dev/hf_manager)
 * Supports Accelerometer (bmi3xy), Magnetometer (qmc6308), Gyroscope (bmi3xy),
 * Ambient Light (tmd2755x12_als), Proximity (tmd2755x12_ps), and Barometer (bmp580).
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

enum {
	HF_MANAGER_SENSOR_DISABLE = 0,
	HF_MANAGER_SENSOR_ENABLE = 1,
	HF_MANAGER_SENSOR_FLUSH = 2,
};

enum {
	SENSOR_TYPE_ACCELEROMETER = 1,
	SENSOR_TYPE_MAGNETIC_FIELD = 2,
	SENSOR_TYPE_GYROSCOPE = 4,
	SENSOR_TYPE_LIGHT = 5,
	SENSOR_TYPE_PRESSURE = 6,
	SENSOR_TYPE_PROXIMITY = 8,
};

struct hf_manager_batch {
	int64_t delay;
	int64_t latency;
} __attribute__((packed, aligned(4)));

struct hf_manager_cmd {
	uint8_t sensor_type;
	uint8_t action : 4;
	uint8_t down_sample : 1;
	uint8_t length;
	uint8_t padding[1];
	int8_t data[48] __attribute__((aligned(4)));
} __attribute__((packed, aligned(4)));

struct hf_manager_event {
	int64_t timestamp;
	uint8_t sensor_type;
	uint8_t accuracy;
	uint8_t action;
	uint8_t padding[1];
	int32_t word[16];
} __attribute__((packed, aligned(4)));

struct sensor_info {
	uint8_t sensor_type;
	uint8_t padding[3];
	uint32_t gain;
	char name[16];
	char vendor[16];
} __attribute__((packed, aligned(4)));

struct ioctl_packet {
	uint8_t sensor_type;
	uint8_t padding[3];
	union {
		bool status;
		int8_t byte[64];
	};
} __attribute__((packed, aligned(4)));

#define HF_MANAGER_REQUEST_REGISTER_STATUS _IOWR('a', 1, struct ioctl_packet)
#define HF_MANAGER_REQUEST_SENSOR_INFO     _IOWR('a', 6, struct ioctl_packet)

static const char *sensor_name(uint8_t type) {
	switch (type) {
	case SENSOR_TYPE_ACCELEROMETER:  return "accelerometer";
	case SENSOR_TYPE_MAGNETIC_FIELD: return "magnetometer";
	case SENSOR_TYPE_GYROSCOPE:      return "gyroscope";
	case SENSOR_TYPE_LIGHT:          return "ambient_light";
	case SENSOR_TYPE_PRESSURE:       return "barometer";
	case SENSOR_TYPE_PROXIMITY:      return "proximity";
	default:                         return "unknown";
	}
}

static int enable_sensor(int fd, uint8_t type, int enable) {
	struct hf_manager_cmd cmd;
	struct hf_manager_batch batch;
	memset(&cmd, 0, sizeof(cmd));
	cmd.sensor_type = type;
	cmd.action = enable ? HF_MANAGER_SENSOR_ENABLE : HF_MANAGER_SENSOR_DISABLE;
	cmd.length = sizeof(batch);
	batch.delay = 200000000LL; /* 200 ms */
	batch.latency = 0;
	memcpy(cmd.data, &batch, sizeof(batch));
	return write(fd, &cmd, sizeof(cmd)) == (ssize_t)sizeof(cmd) ? 0 : -1;
}

int main(int argc, char **argv) {
	int max_events = 20;
	if (argc > 1)
		max_events = atoi(argv[1]);

	int fd = open("/dev/hf_manager", O_RDWR);
	if (fd < 0) {
		perror("open /dev/hf_manager");
		return 1;
	}

	uint8_t types[] = {
		SENSOR_TYPE_ACCELEROMETER,
		SENSOR_TYPE_MAGNETIC_FIELD,
		SENSOR_TYPE_GYROSCOPE,
		SENSOR_TYPE_LIGHT,
		SENSOR_TYPE_PRESSURE,
		SENSOR_TYPE_PROXIMITY,
	};
	uint32_t gains[16] = {0};

	printf("=== Registered SCP Sensors ===\n");
	for (size_t i = 0; i < sizeof(types); i++) {
		struct ioctl_packet pkt;
		memset(&pkt, 0, sizeof(pkt));
		pkt.sensor_type = types[i];
		if (ioctl(fd, HF_MANAGER_REQUEST_SENSOR_INFO, &pkt) == 0) {
			struct sensor_info info;
			memcpy(&info, pkt.byte, sizeof(info));
			gains[types[i]] = info.gain ? info.gain : 1;
			printf("  [%u] %-14s name=%-16s vendor=%-12s gain=%u\n",
			       types[i], sensor_name(types[i]), info.name, info.vendor, info.gain);
			enable_sensor(fd, types[i], 1);
		}
	}

	printf("=== Reading %d sensor events ===\n", max_events);
	struct pollfd pfd = { .fd = fd, .events = POLLIN };
	int count = 0;
	while (count < max_events) {
		int r = poll(&pfd, 1, 3000);
		if (r <= 0) {
			if (r == 0) fprintf(stderr, "Timeout waiting for sensor events\n");
			break;
		}
		struct hf_manager_event ev;
		ssize_t n = read(fd, &ev, sizeof(ev));
		if (n >= (ssize_t)sizeof(ev)) {
			double g = gains[ev.sensor_type] ? (double)gains[ev.sensor_type] : 1.0;
			switch (ev.sensor_type) {
			case SENSOR_TYPE_ACCELEROMETER:
				printf("%-14s ts=%lld (%.3f, %.3f, %.3f) m/s^2\n",
				       sensor_name(ev.sensor_type), (long long)ev.timestamp,
				       ev.word[0] / g, ev.word[1] / g, ev.word[2] / g);
				break;
			case SENSOR_TYPE_MAGNETIC_FIELD:
				printf("%-14s ts=%lld (%.3f, %.3f, %.3f) uT\n",
				       sensor_name(ev.sensor_type), (long long)ev.timestamp,
				       ev.word[0] / g, ev.word[1] / g, ev.word[2] / g);
				break;
			case SENSOR_TYPE_GYROSCOPE:
				printf("%-14s ts=%lld (%.4f, %.4f, %.4f) rad/s\n",
				       sensor_name(ev.sensor_type), (long long)ev.timestamp,
				       ev.word[0] / g, ev.word[1] / g, ev.word[2] / g);
				break;
			case SENSOR_TYPE_LIGHT:
				printf("%-14s ts=%lld %.1f lux\n",
				       sensor_name(ev.sensor_type), (long long)ev.timestamp,
				       ev.word[0] / g);
				break;
			case SENSOR_TYPE_PRESSURE:
				printf("%-14s ts=%lld %.2f hPa\n",
				       sensor_name(ev.sensor_type), (long long)ev.timestamp,
				       ev.word[0] / g);
				break;
			case SENSOR_TYPE_PROXIMITY:
				printf("%-14s ts=%lld %.1f cm (%s)\n",
				       sensor_name(ev.sensor_type), (long long)ev.timestamp,
				       ev.word[0] / g, (ev.word[0] / g < 2.5) ? "NEAR" : "FAR");
				break;
			default:
				printf("%-14s ts=%lld val=%.3f\n",
				       sensor_name(ev.sensor_type), (long long)ev.timestamp,
				       ev.word[0] / g);
				break;
			}
			fflush(stdout);
			count++;
		}
	}

	for (size_t i = 0; i < sizeof(types); i++)
		enable_sensor(fd, types[i], 0);
	close(fd);
	return 0;
}
