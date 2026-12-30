/*
 * devonn-bt-hci: Bridge MediaTek ConnSys /dev/stpbt (raw H4 frames) to Linux BlueZ hci0
 * Uses O_NONBLOCK + adaptive poll timeout (2ms active / 25ms idle) because bt_drv_connac1x.ko
 * BT_poll() checks rxqueue state accurately on poll entry but does not wake poll_wait() on RX IRQ.
 */
#define _XOPEN_SOURCE 600
#define _DEFAULT_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#ifndef N_HCI
#define N_HCI 15
#endif

#define HCIUARTSETPROTO              _IOW('U', 200, int)
#define HCI_UART_H4                  0
#define WMT_IOCTL_GET_CONSYS_STATE   _IOWR(0xa0, 26, char *)

static uint64_t now_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static size_t h4_expected_len(const uint8_t *buf, size_t len) {
	if (len == 0)
		return 0;
	switch (buf[0]) {
	case 0x01: /* HCI Command: [0x01, opcode_lo, opcode_hi, plen, ...] */
		return (len < 4) ? 4 : (4 + (size_t)buf[3]);
	case 0x02: /* HCI ACL Data: [0x02, handle_lo, handle_hi, dlen_lo, dlen_hi, ...] */
		return (len < 5) ? 5 : (5 + ((size_t)buf[3] | ((size_t)buf[4] << 8)));
	case 0x03: /* HCI SCO Data: [0x03, handle_lo, handle_hi, plen, ...] */
		return (len < 4) ? 4 : (4 + (size_t)buf[3]);
	case 0x04: /* HCI Event: [0x04, evt, plen, ...] */
		return (len < 3) ? 3 : (3 + (size_t)buf[2]);
	default:
		return 1;
	}
}

int main(void) {
	setvbuf(stdout, NULL, _IOLBF, 0);
	setvbuf(stderr, NULL, _IOLBF, 0);

	/* Wait for devonn-wmt-init to finish powering on ConnSys MCU */
	struct stat st;
	for (int i = 0; i < 100; i++) {
		if (stat("/run/devonn-wmt.ready", &st) == 0)
			break;
		usleep(200000);
	}

	int bt_fd = -1;
	for (int i = 0; i < 15; i++) {
		bt_fd = open("/dev/stpbt", O_RDWR | O_NOCTTY | O_NONBLOCK);
		if (bt_fd >= 0)
			break;
		fprintf(stderr, "[bt-hci] open /dev/stpbt retry %d: %s\n", i + 1, strerror(errno));
		sleep(1);
	}
	if (bt_fd < 0) {
		perror("[bt-hci] fatal: cannot open /dev/stpbt");
		return 1;
	}
	int wmt_fd = open("/dev/stpwmt", O_RDWR | O_NOCTTY);
	printf("[bt-hci] opened /dev/stpbt (fd=%d, wmt_fd=%d)\n", bt_fd, wmt_fd);

	uint8_t wmt_state[2048];
	uint8_t rx_buf[2048];
	if (wmt_fd >= 0) {
		memset(wmt_state, 0, sizeof(wmt_state));
		ioctl(wmt_fd, WMT_IOCTL_GET_CONSYS_STATE, wmt_state);
	}
	/* Drain any stale RX packets left over before attaching N_HCI */
	struct pollfd dpfd = { .fd = bt_fd, .events = POLLIN };
	while (poll(&dpfd, 1, 15) > 0 && (dpfd.revents & POLLIN)) {
		if (read(bt_fd, rx_buf, sizeof(rx_buf)) <= 0)
			break;
	}

	int master_fd = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
	if (master_fd < 0 || grantpt(master_fd) < 0 || unlockpt(master_fd) < 0) {
		perror("[bt-hci] posix_openpt");
		return 1;
	}
	const char *pts = ptsname(master_fd);
	if (!pts) {
		perror("[bt-hci] ptsname");
		return 1;
	}
	int slave_fd = open(pts, O_RDWR | O_NOCTTY);
	if (slave_fd < 0) {
		perror("[bt-hci] open slave pty");
		return 1;
	}

	struct termios tio;
	if (tcgetattr(slave_fd, &tio) == 0) {
		cfmakeraw(&tio);
		tcsetattr(slave_fd, TCSANOW, &tio);
	}
	if (tcgetattr(master_fd, &tio) == 0) {
		cfmakeraw(&tio);
		tcsetattr(master_fd, TCSANOW, &tio);
	}

	int ldisc = N_HCI;
	if (ioctl(slave_fd, TIOCSETD, &ldisc) < 0) {
		perror("[bt-hci] ioctl TIOCSETD N_HCI");
		return 1;
	}
	if (ioctl(slave_fd, HCIUARTSETPROTO, HCI_UART_H4) < 0) {
		perror("[bt-hci] ioctl HCIUARTSETPROTO H4");
		return 1;
	}
	printf("[bt-hci] attached N_HCI H4 on %s -> BlueZ hci0 active!\n", pts);

	uint8_t tx_buf[4096];
	size_t tx_len = 0;
	uint64_t last_active = now_ms();
	uint64_t last_tx_ms = 0;
	uint64_t last_wake_ms = 0;
	int awaiting_rx = 0;

	struct pollfd pfds[2] = {
		{ .fd = bt_fd, .events = POLLIN },
		{ .fd = master_fd, .events = POLLIN },
	};

	while (1) {
		uint64_t now = now_ms();
		/*
		 * MediaTek STP-PSM enters sleep after 30ms of low density traffic and
		 * can hold a short BTIF RX response until STP wakes to ACT. Querying
		 * WMT_IOCTL_GET_CONSYS_STATE wakes STP via DISABLE_PSM_MONITOR with
		 * zero BT TX packets, flushing BTIF RX in ~27ms (well under 2000ms).
		 */
		if (awaiting_rx && wmt_fd >= 0 &&
		    (now - last_wake_ms >= 45ULL) && (now - last_tx_ms < 1800ULL)) {
			memset(wmt_state, 0, sizeof(wmt_state));
			ioctl(wmt_fd, WMT_IOCTL_GET_CONSYS_STATE, wmt_state);
			last_wake_ms = now_ms();
		}

		int timeout_ms = (awaiting_rx || (now - last_active < 500ULL)) ? 5 : 30;
		int pr = poll(pfds, 2, timeout_ms);
		if (pr < 0) {
			if (errno == EINTR)
				continue;
			perror("[bt-hci] poll");
			break;
		}

		/* Linux N_HCI master PTY -> atomic H4 frames to MediaTek /dev/stpbt */
		if (pfds[1].revents & POLLIN) {
			if (tx_len < sizeof(tx_buf)) {
				ssize_t n = read(master_fd, tx_buf + tx_len, sizeof(tx_buf) - tx_len);
				if (n > 0) {
					tx_len += (size_t)n;
					last_active = now_ms();
				}
			}
			while (tx_len > 0) {
				if (tx_buf[0] < 0x01 || tx_buf[0] > 0x04) {
					memmove(tx_buf, tx_buf + 1, tx_len - 1);
					tx_len--;
					continue;
				}
				size_t need = h4_expected_len(tx_buf, tx_len);
				if (tx_len < need)
					break;
				uint8_t pkt_type = tx_buf[0];
				for (int tries = 0; tries < 50; tries++) {
					ssize_t w = write(bt_fd, tx_buf, need);
					if (w == (ssize_t)need) {
						if (pkt_type == 0x01) {
							awaiting_rx = 1;
							last_tx_ms = now_ms();
							last_wake_ms = last_tx_ms;
						}
						break;
					}
					if (w < 0 && (errno == EAGAIN || errno == ENOSPC || errno == EINTR)) {
						usleep(2000);
						continue;
					}
					perror("[bt-hci] write /dev/stpbt");
					if (w < 0 && errno == EIO)
						goto out;
					break;
				}
				if (tx_len > need)
					memmove(tx_buf, tx_buf + need, tx_len - need);
				tx_len -= need;
			}
		}

		/* MediaTek /dev/stpbt -> Linux N_HCI master PTY (only read on POLLIN to avoid BT_read printk) */
		if (pfds[0].revents & POLLIN) {
			ssize_t n = read(bt_fd, rx_buf, sizeof(rx_buf));
			if (n > 0) {
				last_active = now_ms();
				awaiting_rx = 0;
				/*
				 * Linux 5.10 hci_core.c checks lmp_sync_train_capable() without
				 * checking hdev->commands[32] before sending 0x0c77, which MTK
				 * SOC2_2 rejects with Unknown HCI Command (fixed upstream in 5.16).
				 */
				if (n >= 17 && rx_buf[0] == 0x04 && rx_buf[1] == 0x0e &&
				    rx_buf[4] == 0x04 && rx_buf[5] == 0x10 &&
				    rx_buf[6] == 0x00 && rx_buf[7] == 0x02) {
					rx_buf[9] &= ~0x04;
				}
				ssize_t off = 0;
				while (off < n) {
					ssize_t w = write(master_fd, rx_buf + off, (size_t)(n - off));
					if (w < 0) {
						if (errno == EINTR || errno == EAGAIN) {
							usleep(500);
							continue;
						}
						break;
					}
					off += w;
				}
			} else if (n < 0 && errno != EAGAIN && errno != EINTR) {
				perror("[bt-hci] read /dev/stpbt");
				goto out;
			}
		}

		if ((pfds[0].revents | pfds[1].revents) & (POLLERR | POLLHUP)) {
			fprintf(stderr, "[bt-hci] hangup/error on fd, exiting for systemd restart\n");
			break;
		}
	}

out:
	close(slave_fd);
	close(master_fd);
	if (wmt_fd >= 0)
		close(wmt_fd);
	close(bt_fd);
	return 1;
}
