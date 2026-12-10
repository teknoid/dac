// gcc -Wall -DMCP -DSTDOUT -DDEBUG -I./include -o sysmon sysmon.c mcp.c utils.c network.c mqtt-tx.c lib/mqtt.c lib/mqtt_pal.c

// rewind() does not work on /proc or /sys filesystem --> always open and close the file and do not keep open

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <time.h>

#include <sys/statvfs.h>

#include "utils.h"
#include "mqtt.h"
#include "mcp.h"

#define DELAY					60

#define TIMEFORMAT				"%Y-%m-%dT%H:%M:%S"
#define READ					"r"

#define PROC_MEM				"/proc/meminfo"
#define PROC_STAT				"/proc/stat"
#define PROC_UPTIME				"/proc/uptime"
#define SYS_THERMAL				"/sys/class/thermal/thermal_zone0/temp"

typedef struct telemetry_t {
	float cpu;
	float mem;
	float disk;
	float therm;
} telemetry_t;

static telemetry_t telemetry, *tele = &telemetry;

static long oldstat[7], ncpus, ticks;
static char boot[32];

static void boot_time() {
	int sec = 0, ssec = 0;

	FILE *fd = fopen(PROC_UPTIME, READ);
	if (!fd)
		return xlog("SYSMON fopen " PROC_UPTIME " failed!");

	fscanf(fd, "%d.%ds", &sec, &ssec);
	fclose(fd);

	long ts_boot = time(NULL) - sec;
	struct tm *tm_boot = localtime(&ts_boot);
	strftime(boot, sizeof(boot), TIMEFORMAT, tm_boot);
	xdebug("SYSMON uptime=%ds boot=%s", sec, boot);
}

static void mem() {
	unsigned long total_kb = 0, avail_kb = 0, free_kb = 0, buffers_kb = 0, cached_kb = 0;
	char line[0xff];

	FILE *fd = fopen(PROC_MEM, READ);
	if (!fd)
		return xlog("SYSMON fopen " PROC_MEM " failed!");

	while (fgets(line, sizeof(line), fd)) {
		sscanf(line, "MemTotal: %ld kB", &total_kb);
		sscanf(line, "MemAvailable: %ld kB", &avail_kb);
		sscanf(line, "MemFree: %ld kB", &free_kb);
		sscanf(line, "Buffers: %ld kB", &buffers_kb);
		sscanf(line, "Cached: %ld kB", &cached_kb);
	}
	fclose(fd);

	unsigned long total = total_kb / 1024;
	unsigned long avail = avail_kb / 1024;
	unsigned long free = free_kb / 1024;
	unsigned long used = (total_kb - free_kb - buffers_kb - cached_kb) / 1024;
	tele->mem = used * 100 / (float) total;
	xdebug("SYSMON mem  total=%dMB avail=%dMB free=%dMB --> %.1f%%", total, avail, free, tele->mem);
}

// https://gist.github.com/vgerak/8539104
static void disk() {
	struct statvfs buffer;

	int ret = statvfs("/", &buffer);
	if (!ret) {
		unsigned long total_mb = buffer.f_blocks * buffer.f_frsize / 1024 / 1024;
		unsigned long avail_mb = buffer.f_bfree * buffer.f_frsize / 1024 / 1024;
		unsigned long used_mb = total_mb - avail_mb;
		float total = total_mb / 1024.0;
		float avail = avail_mb / 1024.0;
		float used = used_mb / 1024.0;
		tele->disk = used_mb * 100 / (float) total_mb;
		xdebug("SYSMON disk total=%.1fGB used=%.1fGB avail=%.1fGB --> %.1f%%", total, used, avail, tele->disk);
	}
}

// https://www.idnt.net/en-US/kb/941772
static void stat() {
	long newstat[7], deltas[7];
	char cpu[10];

	FILE *fd = fopen(PROC_STAT, READ);
	if (!fd)
		return xlog("SYSMON fopen " PROC_STAT " failed!");

	fscanf(fd, "%10s %ld %ld %ld %ld %ld %ld %ld", cpu, &newstat[0], &newstat[1], &newstat[2], &newstat[3], &newstat[4], &newstat[5], &newstat[6]);
	fclose(fd);

	// skip this round if we don't have oldstat
	if (!oldstat[0])
		return (void) memcpy(oldstat, newstat, sizeof(newstat));

	// calculate deltas
	for (int i = 0; i < 7; i++)
		deltas[i] = newstat[i] - oldstat[i];

	// user + nice + sys
	long used = deltas[0] + deltas[1] + deltas[2];
	long idle = deltas[3];
	tele->cpu = used * 100 / (float) ticks / (float) ncpus / (float) DELAY;
	float fidle = idle * 100 / (float) ticks / (float) ncpus / (float) DELAY;
	xdebug("SYSMON cpu  ncpus=%d ticks=%d used=%d idle=%d used=%.1f%% idle=%.1f%%", ncpus, ticks, used, idle, tele->cpu, fidle);

	memcpy(oldstat, newstat, sizeof(newstat));
}

static void thermal() {
	char line[0xff];

	FILE *fd = fopen(SYS_THERMAL, READ);
	if (!fd)
		return xlog("SYSMON fopen " SYS_THERMAL " failed!");

	fgets(line, sizeof(line), fd);
	fclose(fd);

	long value = strtol(line, NULL, 0);
	tele->therm = value / 1000.0;
	xdebug("SYSMON thermal temp=%.1f°C", tele->therm);
}

// tasmota style: tele/xxyyzz/STATE :: {json}
static void transmit() {
	char now[32], topic[0xff], message[0xff];

	time_t t = time(NULL);
	struct tm *tm_now = localtime(&t);
	strftime(now, sizeof(now), TIMEFORMAT, tm_now);

#define JSON "{\"Hostname\":\"%s\", \"Time\":\"%s\", \"Boot\":\"%s\", \"Cpu\":\"%.1f\", \"Mem\":\"%.1f\", \"Disk\":%.1f, \"Therm\":%.1f}"

	snprintf(message, 0xff, JSON, mcp->hostname, now, boot, tele->cpu, tele->mem, tele->disk, tele->therm);
	snprintf(topic, 0xff, "tele/%06X/STATE", mcp->id);
	publish(topic, message, 1);
}

static void loop() {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL))
		return xlog("Error setting pthread_setcancelstate");

	while (1) {
		ZEROP(tele);

		mem();
		disk();
		stat();
		thermal();

		transmit();
		sleep(DELAY);
	}
}

static int init() {
	ZERO(oldstat);
	boot_time();

	ncpus = sysconf(_SC_NPROCESSORS_ONLN);
	ticks = sysconf(_SC_CLK_TCK);

	return 0;
}

static void stop() {
	// cleanup and final transmission
	ZEROP(tele);
	transmit();
}

MCP_REGISTER(sysmon, 9, &init, &stop, &loop, NULL);
