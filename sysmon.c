// gcc -Wall -DMCP -DSTDOUT -DDEBUG -I./include -o sysmon sysmon.c mcp.c utils.c network.c mqtt-tx.c lib/mqtt.c lib/mqtt_pal.c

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

#define TIMEFORMAT				"%Y-%m-%dT%H:%M:%S"
#define READ					"r"

#define DELAY					60

#define REWIND(fd, file)		fclose(fd); fd = fopen(file, READ);

#define PROC_MEM				"/proc/meminfo"
#define PROC_STAT				"/proc/stat"
#define SYS_THERMAL				"/sys/class/thermal/thermal_zone0/temp"

typedef struct telemetry_t {
	float cpu;
	float mem;
	float disk;
	float therm;
} telemetry_t;

static telemetry_t telemetry, *tele = &telemetry;

static long oldstat[7], newstat[7];
static long ncpus, ticks;
static char boot[32];
static time_t ts_boot;

static FILE *fd_proc_mem = NULL;
static FILE *fd_proc_stat = NULL;
static FILE *fd_sys_thermal = NULL;

static int gettimesinceboot() {
	FILE *procuptime;
	int sec, ssec;

	procuptime = fopen("/proc/uptime", "r");
	fscanf(procuptime, "%d.%ds", &sec, &ssec);
	fclose(procuptime);
	return (sec * ticks) + ssec;
}

static void mem() {
	unsigned long mem_total_kb = 0, mem_available_kb = 0, mem_free_kb = 0;
	char line[0xff];

	if (!fd_proc_mem)
		return;

	REWIND(fd_proc_mem, PROC_MEM);
	while (fgets(line, sizeof(line), fd_proc_mem)) {
		sscanf(line, "MemTotal: %ld kB", &mem_total_kb);
		sscanf(line, "MemAvailable: %ld kB", &mem_available_kb);
		sscanf(line, "MemFree: %ld kB", &mem_free_kb);
	}

	unsigned long mem_total = mem_total_kb / 1024;
	unsigned long mem_available = mem_available_kb / 1024;
	unsigned long mem_free = mem_free_kb / 1024;
	unsigned long used = mem_total - mem_free;

	tele->mem = used * 100.0 / mem_total;
	xdebug("SYSMON mem  total=%dMB avail=%dMB free=%dMB --> %.1f%%", mem_total, mem_available, mem_free, tele->mem);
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
		tele->disk = used_mb * 100.0 / total_mb;
		xdebug("SYSMON disk total=%.1fGB used=%.1fGB avail=%.1fGB --> %.1f%%", total, used, avail, tele->disk);
	}
}

// https://www.idnt.net/en-US/kb/941772
static void stat() {
	char cpu[10];

	if (!fd_proc_stat)
		return;

	REWIND(fd_proc_stat, PROC_STAT);
	fscanf(fd_proc_stat, "%10s %ld %ld %ld %ld %ld %ld %ld", cpu, &newstat[0], &newstat[1], &newstat[2], &newstat[3], &newstat[4], &newstat[5], &newstat[6]);

	// user + nice + sys
	long old = oldstat[0] + oldstat[1] + oldstat[2];
	long new = newstat[0] + newstat[1] + newstat[2];
	if (old && new) {
		long used = new - old;
		long idle = newstat[3] - oldstat[3];
		tele->cpu = used * 100.0 / (float) ticks / (float) ncpus / (float) DELAY;
		float fidle = idle * 100.0 / (float) ticks / (float) ncpus / (float) DELAY;
		xdebug("SYSMON cpu  ncpus=%d ticks=%d used=%d idle=%d used=%.1f%% used=%.1f%%", ncpus, ticks, used, idle, tele->cpu, fidle);
	}

	memcpy(oldstat, newstat, sizeof(newstat));
}

static void thermal() {
	char line[0xff];

	if (!fd_sys_thermal)
		return;

	REWIND(fd_sys_thermal, SYS_THERMAL);
	fgets(line, sizeof(line), fd_sys_thermal);

	long value = strtol(line, NULL, 0);
	tele->therm = value / 1000.0;
	xdebug("SYSMON thermal temp=%.1f°C", tele->therm);
}

static void transmit() {
	char now[32], topic[0xff], message[0xff];

	time_t t = time(NULL);
	struct tm *tm_now = localtime(&t);
	strftime(now, sizeof(now), TIMEFORMAT, tm_now);

#define JSON "{\"time\":\"%s\", \"boot\":\"%s\", \"cpu\":\"%.1f\", \"mem\":\"%.1f\", \"disk\":%.1f, \"therm\":%.1f}"
	snprintf(message, 0xff, JSON, now, boot, tele->cpu, tele->mem, tele->disk, tele->therm);
	snprintf(topic, 0xff, "system/%s", mcp->hostname);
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
	ncpus = sysconf(_SC_NPROCESSORS_ONLN);
	ticks = sysconf(_SC_CLK_TCK);

	ZERO(oldstat);
	ZERO(newstat);

	fd_proc_mem = fopen(PROC_MEM, READ);
	if (!fd_proc_mem)
		xlog("SYSMON fopen " PROC_MEM " failed!");

	fd_proc_stat = fopen(PROC_STAT, READ);
	if (!fd_proc_stat)
		xlog("SYSMON fopen " PROC_STAT " failed!");

	fd_sys_thermal = fopen(SYS_THERMAL, READ);
	if (!fd_sys_thermal)
		xlog("SYSMON fopen " SYS_THERMAL " failed!");

	// boot time
	ts_boot = time(NULL);
	struct tm *tm_boot = localtime(&ts_boot);
	strftime(boot, sizeof(boot), TIMEFORMAT, tm_boot);

	return 0;
}

static void stop() {
	if (fd_proc_mem)
		fclose(fd_proc_mem);

	if (fd_proc_stat)
		fclose(fd_proc_stat);

	if (fd_sys_thermal)
		fclose(fd_sys_thermal);

	// cleanup and final transmission
	ZEROP(tele);
	transmit();
}

MCP_REGISTER(sysmon, 9, &init, &stop, &loop, NULL);
