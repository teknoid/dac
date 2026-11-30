#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>

#include "tasmota.h"
#include "sensors.h"
#include "utils.h"
#include "mcp.h"

// hexdump -v -e '15 "%10d ""\n"' /var/lib/mcp/sensors.bin
#define SENSORS_FILE			"sensors.bin"

#define SENSORS_JSON			"sensors.json"
#define WRITE_JSON				1

#ifndef TEMP_IN
#define TEMP_IN					22.0
#endif

#ifndef TEMP_OUT
#define TEMP_OUT				15.0
#endif

#ifndef HUMI
#define HUMI					33
#endif

#ifndef LUMI
#define LUMI					6666
#endif

#ifndef TVOC
#define TVOC					199
#endif

#define JSON_KEY(k)				"\"" k "\""
#define JSON_INT(k)				"\"" k "\":%d"
#define JSON_FLOAT(k)			"\"" k "\":%.1f"
#define COMMA					", "

// local sensors memory
static sensors_t sensors[5];

// global sensors pointer, actual and 0, 6, 12, 18 o'clock
sensors_t *sensor = &sensors[0];
sensors_t *sensor0 = &sensors[1], *sensor6 = &sensors[2], *sensor12 = &sensors[3], *sensor18 = &sensors[4];

static void collect() {

#ifdef TRON
	tasmota_t *td = tasmota_get_by_id(DEVKIT1);
	if (td) {
		sensor->tin = td->htu21_temp;
		sensor->tvoc = td->sgp41_tvoc;
		sensor->baro = td->bmp280_baro;
	}
	tasmota_t *tc = tasmota_get_by_id(CARPORT);
	if (tc) {
		sensor->tout = tc->sht31_temp;
		sensor->humi = tc->sht31_humi;
		sensor->lumi = tc->bh1750_lux;
	}
#endif

#ifdef ODROID
	tasmota_t *td = tasmota_get_by_id(DEVKIT1);
	if (td) {
		sensor->tin = td->htu21_temp;
		sensor->tvoc = td->sgp41_tvoc;
		sensor->baro = td->bmp280_baro;
	}
	tasmota_t *tc = tasmota_get_by_id(CARPORT);
	if (tc) {
		sensor->tout = tc->sht31_temp;
		sensor->humi = tc->sht31_humi;
		sensor->lumi = tc->bh1750_lux;
	}
#endif

#ifdef SIMULATOR
	tasmota_t *t = tasmota_get_by_id(PICAM_SENSORS);
	if (t) {
		sensor->tin = t->bmp085_temp;
		sensor->tout = t->bmp085_temp;
		sensor->baro = t->bmp085_baro;
		sensor->lumi = t->bh1750_lux;
	}
#endif

	// TODO collect sensors from RTL433
}

static void dump(const char *n, sensors_t *s) {
	xdebug("SENSORS %s tin=%.1f tout=%.1f humi=%.1f baro=%.1f lumi=%d tvoc=%d", n, s->tin, s->tout, s->humi, s->baro, s->lumi, s->tvoc);
}

static void write_sensors_json() {
	FILE *fp = fopen(RUN SLASH SENSORS_JSON, "wt");
	if (fp == NULL)
		return;

	fprintf(fp, "\{");
	fprintf(fp, JSON_FLOAT("tin") COMMA, sensor->tin);
	fprintf(fp, JSON_FLOAT("tout") COMMA, sensor->tout);
	fprintf(fp, JSON_FLOAT("humi") COMMA, sensor->humi);
	fprintf(fp, JSON_FLOAT("baro") COMMA, sensor->baro);
	fprintf(fp, JSON_INT("lumi") COMMA, sensor->lumi);
	fprintf(fp, JSON_INT("tvoc"), sensor->tvoc);
	fprintf(fp, "}");
	fflush(fp);
	fclose(fp);
}

static void loop() {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL)) {
		xlog("Error setting pthread_setcancelstate");
		return;
	}

	// wait for tasmota discovery
	sleep(1);

	while (1) {
		LOCALTIME

		collect();

		// store sensors four times per day
		if (now->tm_min == 0 || now->tm_min == 1)
			switch (now->tm_hour) {
			case 0:
				memcpy(sensor0, sensor, sizeof(sensors_t));
				dump("sensor00", sensor0);
				break;
			case 6:
				memcpy(sensor6, sensor, sizeof(sensors_t));
				dump("sensor06", sensor6);
				break;
			case 12:
				memcpy(sensor12, sensor, sizeof(sensors_t));
				dump("sensor12", sensor12);
				break;
			case 18:
				memcpy(sensor18, sensor, sizeof(sensors_t));
				dump("sensor18", sensor18);
				break;
			default:
			}

		if (WRITE_JSON)
			write_sensors_json();

		// store state once per day
		if (DAILY)
			store_blob(STATE SLASH SENSORS_FILE, sensors, sizeof(sensors));

		sleep(60);
	}
}

static int init() {
	load_blob(STATE SLASH SENSORS_FILE, sensors, sizeof(sensors));

	// sensor default values
	sensor->tin = UINT16_MAX;
	sensor->tout = UINT16_MAX;
	sensor->humi = UINT16_MAX;
	sensor->baro = UINT16_MAX;
	sensor->lumi = UINT16_MAX;
	sensor->tvoc = UINT16_MAX;

	return 0;
}

static void stop() {
	store_blob(STATE SLASH SENSORS_FILE, sensors, sizeof(sensors));
}

MCP_REGISTER(sensors, 5, &init, &stop, &loop);
