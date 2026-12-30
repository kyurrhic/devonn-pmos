/*
 * devonn-bionic-shim: Minimal Android Bionic LD_PRELOAD shim for running
 * stock MediaTek vendor daemons (mnld, mcDriverDaemon) natively on Linux/Nura.
 * Supplies static device system properties and forwards Android logd output to stderr.
 */
#include <stdarg.h>
#include <stddef.h>

extern int strcmp(const char *a, const char *b);
extern size_t strlen(const char *s);
extern void *memcpy(void *dst, const void *src, size_t n);
extern int vsnprintf(char *str, size_t size, const char *fmt, va_list ap);
extern int snprintf(char *str, size_t size, const char *fmt, ...);
extern long write(int fd, const void *buf, size_t count);

struct prop_kv {
	const char *key;
	const char *val;
};

static const struct prop_kv g_props[] = {
	{ "vendor.connsys.driver.ready", "yes" },
	{ "vendor.service.nvram_init", "Ready" },
	{ "persist.vendor.connsys.chipid", "0x6855" },
	{ "vendor.connsys.adie.chipid", "0x6631" },
	{ "ro.vendor.hw.device", "devonn" },
	{ "ro.product.device", "devonn" },
	{ "ro.vendor.gps.chrdev", "gps_drv_stp" },
	{ "ro.hardware", "mt6855" },
	{ "ro.board.platform", "mt6855" },
	{ "ro.vendor.mtk_gps_support", "1" },
	{ "ro.vendor.mtk_agps_app", "0" },
	{ "debug.debug_nmea", "1" },
	{ "vendor.debug.gps.mnld.nmea", "1" },
	{ NULL, NULL }
};

static int lookup_prop(const char *key, char *out) {
	if (!key || !out)
		return 0;
	for (size_t i = 0; g_props[i].key != NULL; i++) {
		if (strcmp(key, g_props[i].key) == 0) {
			size_t n = strlen(g_props[i].val);
			if (n > 91)
				n = 91;
			memcpy(out, g_props[i].val, n);
			out[n] = '\0';
			return (int)n;
		}
	}
	return -1;
}

int __system_property_get(const char *key, char *value) {
	int r = lookup_prop(key, value);
	if (r >= 0)
		return r;
	if (value)
		value[0] = '\0';
	return 0;
}

int property_get(const char *key, char *value, const char *default_value) {
	int r = lookup_prop(key, value);
	if (r >= 0)
		return r;
	if (default_value && value) {
		size_t n = strlen(default_value);
		if (n > 91)
			n = 91;
		memcpy(value, default_value, n);
		value[n] = '\0';
		return (int)n;
	}
	if (value)
		value[0] = '\0';
	return 0;
}

int property_set(const char *key, const char *value) {
	(void)key;
	(void)value;
	return 0;
}

int __android_log_write(int prio, const char *tag, const char *text) {
	char line[1024];
	int n = snprintf(line, sizeof(line), "[%d/%s] %s\n",
			 prio, tag ? tag : "bionic", text ? text : "");
	if (n > 0) {
		if ((size_t)n >= sizeof(line))
			n = (int)sizeof(line) - 1;
		(void)write(2, line, (size_t)n);
	}
	return n;
}

int __android_log_vprint(int prio, const char *tag, const char *fmt, va_list ap) {
	char msg[896];
	vsnprintf(msg, sizeof(msg), fmt ? fmt : "", ap);
	return __android_log_write(prio, tag, msg);
}

int __android_log_print(int prio, const char *tag, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	int r = __android_log_vprint(prio, tag, fmt, ap);
	va_end(ap);
	return r;
}
