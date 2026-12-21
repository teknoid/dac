/*****************************************************************************

 read BMP085 / BMP280 temperature sensors
 read BH1750 ambient light sensor

 ****************************************************************************/

// gcc -Wall -DMCP -I./include -o sensors i2c-sensors.c i2c.c utils.c network.c mcp.c

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <math.h>

#include "tasmota-devices.h"
#include "sensors.h"
#include "utils.h"
#include "mqtt.h"
#include "i2c.h"
#include "mcp.h"

#ifndef I2C
#define I2C						"/dev/i2c-0"
#endif

#define JSON_KEY(k)				"\"" k "\""
#define JSON_INT(k)				"\"" k "\":%d"
#define JSON_FLOAT(k)			"\"" k "\":%.1f"

#define MEAN					10
#define WRITE_SYSFSLIKE			0
#define PUBLISH_SINGLE			0

#define BMP280					"BMP280"
#define BMP280_ADDR				0x76

#define BMP085					"BMP085"
#define BMP085_ADDR				0x77
#define BMP085_OVERSAMPLE		3

#define BH1750					"BH1750"
#define BH1750_ADDR				0x23
#define BH1750_POWERDOWN		0x00
#define BH1750_POWERON			0x01
#define BH1750_RESET			0x07
#define BH1750_CHM				0x10
#define BH1750_CHM2				0x11
#define BH1750_CLM				0x13
#define BH1750_OTHM				0x20
#define BH1750_OTHM2			0x21
#define BH1750_OTLM				0x23

typedef struct t_bmp085_cal {
	int16_t ac1;
	int16_t ac2;
	int16_t ac3;
	uint16_t ac4;
	uint16_t ac5;
	uint16_t ac6;
	int16_t b1;
	int16_t b2;
	int16_t mb;
	int16_t mc;
	int16_t md;
	uint8_t ok;
} t_bmp085_cal;
static t_bmp085_cal bmp085_cal;

typedef struct t_bmp280_cal {
	uint16_t dig_t1;
	int16_t dig_t2;
	int16_t dig_t3;
	uint16_t dig_p1;
	int16_t dig_p2;
	int16_t dig_p3;
	int16_t dig_p4;
	int16_t dig_p5;
	int16_t dig_p6;
	int16_t dig_p7;
	int16_t dig_p8;
	int16_t dig_p9;
	uint8_t ok;
} t_bmp280_cal;
static t_bmp280_cal bmp280_cal;

// BH1750 luminousity
static uint16_t bh1750_raw, bh1750_lux;

// BMP085 temperature + barometric pressure
static float bmp085_temp, bmp085_baro;
static uint16_t bmp085_temp_raw;
static uint32_t bmp085_baro_raw;

// BMP280 temperature + barometric pressure
static float bmp280_temp, bmp280_baro;
static int32_t bmp280_temp_raw, bmp280_baro_raw;

static int i2cfd;

// https://forums.raspberrypi.com/viewtopic.php?t=38023
static void read_bh1750() {
	uint16_t raw = 0, lores = 0, hires1 = 0, hires2 = 0;
	uint32_t sum = 0;

	// powerup
	i2c_put(i2cfd, BH1750_ADDR, BH1750_POWERON);
	msleep(111);

	// test low resolution mode 4lx, 16ms
	i2c_put(i2cfd, BH1750_ADDR, BH1750_CLM);
	msleep(33);
	i2c_get_int(i2cfd, BH1750_ADDR, &lores);
	xdebug("I2C-SENSORS BH1750 lores=%d lux=%.1f", lores, lores / 1.2);

	// test high resolution mode 1lx, 120ms
	i2c_put(i2cfd, BH1750_ADDR, BH1750_CHM);
	msleep(222);
	i2c_get_int(i2cfd, BH1750_ADDR, &hires1);
	xdebug("I2C-SENSORS BH1750 hires1=%d lux=%.1f", hires1, hires1 / 1.2);

	// test high resolution mode 0.5lx, 120ms
	i2c_put(i2cfd, BH1750_ADDR, BH1750_CHM2);
	msleep(222);
	i2c_get_int(i2cfd, BH1750_ADDR, &hires2);
	xdebug("I2C-SENSORS BH1750 hires2=%d lux=%.1f", hires2, hires2 / 2.4);

	// use highres1 mode if we have integer overflow in highres2 mode
	i2c_put(i2cfd, BH1750_ADDR, hires2 < UINT16_MAX ? BH1750_CHM2 : BH1750_CHM);
	for (int i = 0; i < MEAN; i++) {
		msleep(333);
		i2c_get_int(i2cfd, BH1750_ADDR, &raw);
		sum += raw;
	}

	// powerdown
	i2c_put(i2cfd, BH1750_ADDR, BH1750_POWERDOWN);

	// calculate average
	bh1750_raw = sum / MEAN;
	bh1750_lux = hires2 < UINT16_MAX ? (bh1750_raw / 2.4) : (bh1750_raw / 1.2);
	if (!bh1750_lux)
		bh1750_lux = bh1750_raw; // stretch
	xdebug("I2C-SENSORS BH1750 raw=%d lux=%d", bh1750_raw, bh1750_lux);
}

// https://forums.raspberrypi.com/viewtopic.php?t=16968
static void read_bmp085() {
	if (!bmp085_cal.ok)
		return;

	// read id register
	uint8_t id;
	i2c_read(i2cfd, BMP085_ADDR, 0xD0, &id);
	if (id != 0x55)
		return xlog("No BMP085 detected");

	// temperature
	i2c_write(i2cfd, BMP085_ADDR, 0xF4, 0x2E);
	msleep(5);
	i2c_read_int(i2cfd, BMP085_ADDR, 0xF6, &bmp085_temp_raw);
	int x1 = (((int) bmp085_temp_raw - (int) bmp085_cal.ac6) * (int) bmp085_cal.ac5) >> 15;
	int x2 = ((int) bmp085_cal.mc << 11) / (x1 + bmp085_cal.md);
	int b5 = x1 + x2;
	int t = (b5 + 8) >> 4;
	xdebug("I2C-SENSORS BMP085 temperature x 10 = %d", t);
	bmp085_temp = t / 10.0;

	// pressure
	uint8_t buf[3];
	i2c_write(i2cfd, BMP085_ADDR, 0xF4, 0x34 + (BMP085_OVERSAMPLE << 6));
	msleep(2 + (3 << BMP085_OVERSAMPLE));
	i2c_read_block(i2cfd, BMP085_ADDR, 0xF6, buf, 3);
	bmp085_baro_raw = ((buf[0] << 16) | (buf[1] << 8) | buf[2]) >> (8 - BMP085_OVERSAMPLE);
	int b6 = b5 - 4000;
	x1 = (bmp085_cal.b2 * (b6 * b6) >> 12) >> 11;
	x2 = (bmp085_cal.ac2 * b6) >> 11;
	int x3 = x1 + x2;
	int b3 = (((((int) bmp085_cal.ac1) * 4 + x3) << BMP085_OVERSAMPLE) + 2) >> 2;
	x1 = (bmp085_cal.ac3 * b6) >> 13;
	x2 = (bmp085_cal.b1 * ((b6 * b6) >> 12)) >> 16;
	x3 = ((x1 + x2) + 2) >> 2;
	unsigned int b4 = (bmp085_cal.ac4 * (unsigned int) (x3 + 32768)) >> 15;
	unsigned int b7 = ((unsigned int) (bmp085_baro_raw - b3) * (50000 >> BMP085_OVERSAMPLE));
	int p;
	if (b7 < 0x80000000)
		p = (b7 << 1) / b4;
	else
		p = (b7 / b4) << 1;
	x1 = (p >> 8) * (p >> 8);
	x1 = (x1 * 3038) >> 16;
	x2 = (-7357 * p) >> 16;
	p += (x1 + x2 + 3791) >> 4;
	xdebug("I2C-SENSORS BMP085 pressure x 100 = %d", p);
	bmp085_baro = p / 100.0;

	xdebug("I2C-SENSORS BMP085 temp=%d baro=%d (raw)", bmp085_temp_raw, bmp085_baro_raw);
	xdebug("I2C-SENSORS BMP085 temp=%0.1f°C baro=%0.1fhPa", bmp085_temp, bmp085_baro);
}

static void read_bmp280() {
	if (!bmp280_cal.ok)
		return;

	// read id register
	uint8_t id;
	i2c_read(i2cfd, BMP280_ADDR, 0xD0, &id);
	if (id != 0x58)
		return xlog("No BMP280 detected");

	// control: T oversample x2, P oversample x2, normal mode
	uint8_t control = ((2 & 0x7) << 5) | ((5 & 0x7) << 2) | (3 & 0x3);
	i2c_write(i2cfd, BMP280_ADDR, 0xF4, control);

	// configuration: 0.5 ms delay, 16x filter, no 3-wire SPI
	uint8_t config = ((0 & 0x7) << 5) | ((4 & 0x7) << 2) | (0 & 1);
	i2c_write(i2cfd, BMP280_ADDR, 0xF5, config);

	msleep(5);

	// 3 bytes pressure, 3 bytes temperature
	uint8_t data[6];
	i2c_read_block(i2cfd, BMP280_ADDR, 0xF7, data, 6);

	// convert the three bytes to 20bit raw integer values
	bmp280_baro_raw = (int32_t) data[0] << 12 | (int32_t) data[1] << 4 | (int32_t) data[2] >> 4;
	bmp280_temp_raw = (int32_t) data[3] << 12 | (int32_t) data[4] << 4 | (int32_t) data[5] >> 4;

	// compute the temperature
	int32_t t = 0, t1, t2, t_fine;
	t1 = (((bmp280_temp_raw >> 3) - (bmp280_cal.dig_t1 << 1)) * bmp280_cal.dig_t2) >> 11;
	t2 = (((((bmp280_temp_raw >> 4) - bmp280_cal.dig_t1) * ((bmp280_temp_raw >> 4) - bmp280_cal.dig_t1)) >> 12) * bmp280_cal.dig_t3) >> 14;
	t_fine = t1 + t2;
	t = (t_fine * 5 + 128) >> 8;
	xdebug("I2C-SENSORS BMP280 temperature x 100 = %d", t);
	bmp280_temp = t / 100.0;

	// compute the pressure
	int64_t p = 0, p1, p2;
	p1 = t_fine - 128000;
	p2 = p1 * p1 * bmp280_cal.dig_p6;
	p2 = p2 + ((p1 * bmp280_cal.dig_p5) << 17);
	p2 = p2 + (((int64_t) bmp280_cal.dig_p4) << 35);
	p1 = ((p1 * p1 * bmp280_cal.dig_p3) >> 8) + ((p1 * bmp280_cal.dig_p2) << 12);
	p1 = (((int64_t) 1 << 47) + p1) * ((int64_t) bmp280_cal.dig_p1) >> 33;
	if (p1 != 0) {
		p = 1048576 - bmp280_baro_raw;
		p = ((p << 31) - p2) * 3125 / p1;
		p1 = (bmp280_cal.dig_p9 * (p >> 13) * (p >> 13)) >> 25;
		p2 = (bmp280_cal.dig_p8 * p) >> 19;
		p = ((p + p1 + p2) >> 8) + ((bmp280_cal.dig_p7) << 4);
	}
	xdebug("I2C-SENSORS BMP280 pressure x 256 x 100 = %d", p);
	bmp280_baro = p / 256.0 / 100.0;

	xdebug("I2C-SENSORS BMP280 temp=%d baro=%d (raw)", bmp280_temp_raw, bmp280_baro_raw);
	xdebug("I2C-SENSORS BMP280 temp=%0.1f°C baro=%0.1fhPa", bmp280_temp, bmp280_baro);
}

// tasmota style: tele/xxyyzz/SENSOR :: {json}
static void publish_sensors() {
	char topic[64], message[BUF256], value[64];

	snprintf(topic, 64, "tele/%06x/SENSOR", mcp->id);

	strcpy(message, "{");
	snprintf(value, 64, JSON_KEY(BMP085) ":{\"Temperature\":%.1f, \"Pressure\":%.1f}" COMMA, bmp085_temp, bmp085_baro);
	strncat(message, value, 64);
	snprintf(value, 64, JSON_KEY(BMP280) ":{\"Temperature\":%.1f, \"Pressure\":%.1f}" COMMA, bmp280_temp, bmp280_baro);
	strncat(message, value, 64);
	snprintf(value, 64, JSON_KEY(BH1750) ":{\"Illuminance\":%d}", bh1750_lux);
	strncat(message, value, 64);
	strcat(message, "}");

#ifdef PICAM
	publish(topic, message, 1);
#endif
}

// single mode: hostname/SENSOR/name :: value
static void publish_sensor(const char *sensor, const char *name, const char *message) {
	char topic[128];
	snprintf(topic, 128, "%s/%s/%s", mcp->hostname, sensor, name);

#ifdef PICAM
	publish(topic, message, 0);
#endif
}

static void publish_sensors_single() {
	char cvalue[8];

	snprintf(cvalue, 6, "%u", bh1750_raw);
	publish_sensor(BH1750, "lum_raw", cvalue);

	snprintf(cvalue, 6, "%u", bh1750_lux);
	publish_sensor(BH1750, "lum_lux", cvalue);

	snprintf(cvalue, 5, "%0.1f", bmp085_temp);
	publish_sensor(BMP085, "temp", cvalue);

	snprintf(cvalue, 8, "%0.1f", bmp085_baro);
	publish_sensor(BMP085, "baro", cvalue);

	snprintf(cvalue, 5, "%0.1f", bmp280_temp);
	publish_sensor(BMP280, "temp", cvalue);

	snprintf(cvalue, 8, "%0.1f", bmp280_baro);
	publish_sensor(BMP280, "baro", cvalue);
}

static void write_sensors_sysfslike() {
	char cvalue[8];

	snprintf(cvalue, 6, "%u", bh1750_raw);
	create_sysfslike(RAM, "lum_raw", cvalue, "%s", BH1750);

	snprintf(cvalue, 6, "%u", bh1750_lux);
	create_sysfslike(RAM, "lum_lux", cvalue, "%s", BH1750);

	snprintf(cvalue, 5, "%0.1f", bmp085_temp);
	create_sysfslike(RAM, "temp", cvalue, "%s", BMP085);

	snprintf(cvalue, 8, "%0.1f", bmp085_baro);
	create_sysfslike(RAM, "baro", cvalue, "%s", BMP085);

	snprintf(cvalue, 5, "%0.1f", bmp280_temp);
	create_sysfslike(RAM, "temp", cvalue, "%s", BMP280);

	snprintf(cvalue, 8, "%0.1f", bmp280_baro);
	create_sysfslike(RAM, "baro", cvalue, "%s", BMP280);
}

static void loop() {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL))
		return xlog("Error setting pthread_setcancelstate");

	while (1) {
		read_bmp085();
		read_bmp280();
		read_bh1750();

		publish_sensors();

		if (PUBLISH_SINGLE)
			publish_sensors_single();

		if (WRITE_SYSFSLIKE)
			write_sensors_sysfslike();

#ifdef PICAM
		sensor->tin = bmp085_temp;
		sensor->baro = bmp085_baro;
		sensor->lumi = bh1750_lux;
#endif

		sleep(60);
	}
}

static int init() {
	if ((i2cfd = open(I2C, O_RDWR)) < 0)
		return xerr("I2C-SENSORS error opening  %s", I2C);
	xlog("I2C-SENSORS opened I2C device %s as %d", I2C, i2cfd);

	// read BMP085 calibration data - block read does not work here
	ZERO(bmp085_cal);
	i2c_read_int(i2cfd, BMP085_ADDR, 0xAA, (uint16_t*) &bmp085_cal.ac1);
	i2c_read_int(i2cfd, BMP085_ADDR, 0xAC, (uint16_t*) &bmp085_cal.ac2);
	i2c_read_int(i2cfd, BMP085_ADDR, 0xAE, (uint16_t*) &bmp085_cal.ac3);
	i2c_read_int(i2cfd, BMP085_ADDR, 0xB0, &bmp085_cal.ac4);
	i2c_read_int(i2cfd, BMP085_ADDR, 0xB2, &bmp085_cal.ac5);
	i2c_read_int(i2cfd, BMP085_ADDR, 0xB4, &bmp085_cal.ac6);
	i2c_read_int(i2cfd, BMP085_ADDR, 0xB6, (uint16_t*) &bmp085_cal.b1);
	i2c_read_int(i2cfd, BMP085_ADDR, 0xB8, (uint16_t*) &bmp085_cal.b2);
	i2c_read_int(i2cfd, BMP085_ADDR, 0xBA, (uint16_t*) &bmp085_cal.mb);
	i2c_read_int(i2cfd, BMP085_ADDR, 0xBC, (uint16_t*) &bmp085_cal.mc);
	if (!i2c_read_int(i2cfd, BMP085_ADDR, 0xBE, (uint16_t*) &bmp085_cal.md))
		bmp085_cal.ok = 1;

	// read BMP280 calibration data
	ZERO(bmp280_cal);
	if (!i2c_read_block(i2cfd, BMP280_ADDR, 0x88, (uint8_t*) &bmp280_cal, 24))
		bmp280_cal.ok = 1;

	// sensor default values
	bh1750_lux = UINT16_MAX;
	bmp085_temp = bmp085_baro = UINT16_MAX;
	bmp280_temp = bmp280_baro = UINT16_MAX;

	return 0;
}

static void stop() {
	if (i2cfd > 0)
		close(i2cfd);
}

MCP_REGISTER(sensors_i2c, 5, &init, &stop, &loop, NULL);
