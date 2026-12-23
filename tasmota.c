#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <limits.h>
#include <string.h>

#include <linux/input-event-codes.h>

#include <frozen.h>

#include "tasmota.h"
#include "tasmota-config.h"
#include "ledstrip.h"
#include "flamingo.h"
#include "notify.h"
#include "solar.h"
#include "utils.h"
#include "xmas.h"
#include "mqtt.h"
#include "mpd.h"
#include "mcp.h"

#define LUX_NOTIFY				999
#define LCD_COLS				16
#define LCD_TIMER				30

#define MESSAGE_ON				(message[0] == 'O' && message[1] == 'N')
#define POWER_ON 				(power[0] == 'O' && power[1] == 'N')

#define DISCOVERY				"discovery"
#define ON						"ON"
#define OFF						"OFF"
#define ONLINE					"Online"
#define OFFLINE					"Offline"

#define TOPIC_LEN				32
#define PREFIX_LEN				32
#define SUFFIX_LEN				32

static tasmota_t *tasmota = NULL;

static char lcd_title[BUF32 + 1], lcd_text[BUF32 + 1];
static int lcd_timer, lcd_timer_old, lcd_overflow, shift;

static void timers() {
	tasmota_t *t = tasmota;

	while (t) {
		if (t->timer) {
			t->timer--;
			if (t->timer == 0) {
				for (int r = 0; r < RELAY_MAX; r++)
					if (t->relay[r])
						tasmota_power(t->id, r, 0);
			}
		}
		t = t->next;
	}
}

static void air_quality() {
	char line1[BUF16 + 1], line2[BUF16];

	tasmota_t *t = tasmota_get_by_id(DESK);
	if (!t)
		return;

	// SGP30 2500 / 1500
	if (t->sgp41_tvoc > 300) {
		snprintf(line1, BUF16, "SGP41 NOx %d", t->sgp41_nox);
		snprintf(line2, BUF16, "SGP41 TVOC %d", t->sgp41_tvoc);
		notify(line1, line2, "rüüüülps.wav", 0);
	} else if (t->sgp41_tvoc > 200) {
		snprintf(line1, BUF16, "SGP41 NOx %d", t->sgp41_nox);
		snprintf(line2, BUF16, "SGP41 TVOC %d", t->sgp41_tvoc);
		notify(line1, line2, "furz hihihi.wav", 0);
	}
}

static void lcd_print_l1_l2(const char *line1, const char *line2) {
	char topic[TOPIC_LEN + 1], message[BUF256 + 1];

	snprintf(topic, TOPIC_LEN, "cmnd/%06X/DisplayText", DESK);
	snprintf(message, BUF256, "[zl1c1]%s[l2c1]%s", line1, line2);
	publish(topic, message, 0);
}

static int find_space(const char *text) {
	if (strlen(text) < LCD_COLS)
		return strlen(text);

	for (int i = LCD_COLS; i; i--)
		if (text[i] == 0x20)
			return i;

	return LCD_COLS;
}

static void lcd_print_split(const char *text) {
	char line1[LCD_COLS + 1], line2[LCD_COLS + 1];
	ZERO(line1);
	ZERO(line2);

	int x = find_space(text);
	int y = *(text + x) == 0x20 ? x + 1 : x;
	strncpy(line1, text, x);
	strncpy(line2, text + y, LCD_COLS);
	lcd_print_l1_l2(line1, line2);
	xdebug("TASMOTA lcd text=%s x=%d y=%d line1='%s' line2='%s'", text, x, y, line1, line2);
}

// enable i2cdriver3, DisplayModel 1, DisplayWidth 16, DisplayHeight 2, DisplayMode 0
static void lcd() {
	char topic[TOPIC_LEN + 1];

	if (!lcd_overflow && lcd_timer == LCD_TIMER)
		// fits on both lines - print at once
		lcd_print_l1_l2(lcd_title, lcd_text);
	else if (lcd_overflow && lcd_timer % 10 == 0)
		// print title on both lines
		lcd_print_split(lcd_title);
	else if (lcd_overflow && lcd_timer % 10 == 5)
		// print text on both lines
		lcd_print_split(lcd_text);

	// switch display on (if not already on)
	if (lcd_timer == LCD_TIMER && !lcd_timer_old) {
		snprintf(topic, TOPIC_LEN, "cmnd/%06X/DisplayDimmer", DESK);
		publish(topic, "1", 0);
	}

	lcd_timer--;

	// switch display off
	if (!lcd_timer) {
		snprintf(topic, TOPIC_LEN, "cmnd/%06X/DisplayDimmer", DESK);
		publish(topic, "0", 0);
	}
}

static const tasmota_config_t* get_config(unsigned int id) {
	for (int i = 0; i < ARRAY_SIZE(tasmota_config); i++)
		if (tasmota_config[i].id == id)
			return &tasmota_config[i];

	return 0;
}

// find existing tasmota state or create a new one
static tasmota_t* get_by_id(unsigned int id) {
	tasmota_t *t = tasmota;
	while (t) {
		if (t->id == id)
			return t;
		t = t->next;
	}

	tasmota_t *tnew = malloc(sizeof(tasmota_t));
	tnew->id = id;
	tnew->online = 0;
	tnew->next = NULL;

	if (!tasmota)
		// this is the head
		tasmota = tnew;
	else {
		// append to last in chain
		t = tasmota;
		while (t->next)
			t = t->next;
		t->next = tnew;
	}

	xdebug("TASMOTA %06X created new state", tnew->id);
	return tnew;
}

// execute tasmota BACKLOG command via mqtt publish
static int backlog(unsigned int id, const char *message) {
	char topic[TOPIC_LEN];
	snprintf(topic, TOPIC_LEN, "cmnd/%6X/Backlog", id);
	xlog("TASMOTA %06X executing backlog command :: %s", id, message);
	return publish(topic, message, 0);
}

// trigger a button press event
static void trigger(tasmota_t *t, int button, int action) {

	// we do not track button 'release', only button 'press'
	if (!action)
		return;

	xlog("TASMOTA %06X trigger %d %d", t->id, button, action);

	if (t->id == KUECHE && button == 2) {
		// forcing first boiler to heat up for 10 minutes
#ifdef SOLAR
		solar_toggle_name("boiler1");
#endif
		return;
	}

	// check tasmota-config.h
	for (int i = 0; i < ARRAY_SIZE(tasmota_config); i++) {
		const tasmota_config_t *tc = &tasmota_config[i];

		int power = 0;
		if (tc->relay == 0)
			power = t->relay[0];
		else if (tc->relay == 1)
			power = t->relay[1];
		else if (tc->relay == 2)
			power = t->relay[2];
		else if (tc->relay == 3)
			power = t->relay[3];
		else if (tc->relay == 4)
			power = t->relay[4];

		if (tc->t1 == t->id && tc->t1b == button)
			tasmota_power(tc->id, tc->relay, !power);

		if (tc->t2 == t->id && tc->t2b == button)
			tasmota_power(tc->id, tc->relay, !power);

		if (tc->t3 == t->id && tc->t3b == button)
			tasmota_power(tc->id, tc->relay, !power);

		if (tc->t4 == t->id && tc->t4b == button)
			tasmota_power(tc->id, tc->relay, !power);
	}
}

// decode flamingo message
static int flamingo(unsigned int code) {
	uint16_t xmitter = 0;
	uint8_t command = 0, channel = 0, payload = 0, rolling = 0;

#ifdef FLAMINGO
	flamingo28_decode(code, &xmitter, &command, &channel, &payload, &rolling);
#endif

	xdebug("TASMOTA flamingo xmitter=%04x command=%d channel=%d payload=%d rolling=%d", xmitter, command, channel, payload, rolling);

	switch (xmitter) {
	case WHITE1:
	case WHITE2:
		switch (channel) {
		case 1:
			if (command == 2)
				tasmota_xmas(1);
			else if (command == 0)
				tasmota_xmas(0);
			break;
		default:
		}
		break;
	default:
	}
	return 0;
}

// update tasmota shutter position
static int update_shutter(tasmota_t *t, unsigned int position) {
	t->position = position;
	xlog("TASMOTA %06X updated shutter position to %d", t->id, position);
	return 0;
}

// update tasmota relay power state
static void update_power(tasmota_t *t, unsigned int relay, unsigned int power) {
	t->relay[relay] = power;

	// set relay0 and relay1 identical - tamota responds always with POWER1 even if only one relay is configured
	if (relay == 0)
		t->relay[1] = power;
	if (relay == 1)
		t->relay[0] = power;

	xdebug("TASMOTA %06X update name=%s relay=%d power=%d", t->id, t->name, relay, power);
}

static void scan_power(tasmota_t *t, const char *message, size_t msize) {
	unsigned int ip;
	char power[8];

	// tele/5E40EC/STATE {"Time":"2025-12-28T01:12:48","Uptime":"28T13:59:11","UptimeSec":2469551,"POWER1":"OFF","POWER2":"OFF", ...
	if (json_scanf(message, msize, "{POWER:%s}", &power))
		update_power(t, 0, POWER_ON);
	if (json_scanf(message, msize, "{POWER1:%s}", &power))
		update_power(t, 1, POWER_ON);
	if (json_scanf(message, msize, "{POWER2:%s}", &power))
		update_power(t, 2, POWER_ON);
	if (json_scanf(message, msize, "{POWER3:%s}", &power))
		update_power(t, 3, POWER_ON);
	if (json_scanf(message, msize, "{POWER4:%s}", &power))
		update_power(t, 4, POWER_ON);

	// stat/5E40EC/STATUS {"Status":{"Module":0,"DeviceName":"plug6","FriendlyName":["plug6",""],"Topic":"5E40EC","ButtonTopic":"0","Power":"00","PowerLock":"00", ...
	if (json_scanf(message, msize, "{Power:%d}", &ip))
		update_power(t, 0, ip);
	if (json_scanf(message, msize, "{Power1:%d}", &ip))
		update_power(t, 1, ip);
	if (json_scanf(message, msize, "{Power2:%d}", &ip))
		update_power(t, 2, ip);
	if (json_scanf(message, msize, "{Power3:%d}", &ip))
		update_power(t, 3, ip);
	if (json_scanf(message, msize, "{Power4:%d}", &ip))
		update_power(t, 4, ip);
}

static void scan_sensor(tasmota_t *t, const char *message, size_t msize) {
	char *analog = NULL;
	char *esp32 = NULL;
	char *ds18b20 = NULL;
	char *bh1750 = NULL;
	char *bmp280 = NULL;
	char *bmp085 = NULL;
	char *sht3x = NULL;
	char *htu21 = NULL;
	char *aht2x = NULL;
	char *gp8403 = NULL;
	char *sgp30 = NULL;
	char *sgp41 = NULL;

#define PATTERN_SENSORS "{ANALOG:%Q, ESP32:%Q, DS18B20:%Q, BH1750:%Q, BMP280:%Q, BMP085:%Q, SHT3X:%Q, HTU21:%Q, AHT2X:%Q, GP8403:%Q, SGP30:%Q, SGP41:%Q}"
	json_scanf(message, msize, PATTERN_SENSORS, &analog, &esp32, &ds18b20, &bh1750, &bmp280, &bmp085, &sht3x, &htu21, &aht2x, &gp8403, &sgp30, &sgp41);

	if (analog) {
		json_scanf(analog, strlen(analog), "{A0:%d, A1:%d, A2:%d, A3:%d}", &t->a0, &t->a1, &t->a2, &t->a3);
		free(analog);
		xdebug("TASMOTA sensor ANALOG A0=%d A1=%d A2=%d A3=%d", t->a0, t->a1, t->a2, t->a3);
	}

	if (esp32) {
		json_scanf(esp32, strlen(esp32), "{Temperature:%f}", &t->esp32_temp);
		free(esp32);
		xdebug("TASMOTA sensor ESP32 %.1f °C", t->esp32_temp);
	}

	if (ds18b20) {
		json_scanf(ds18b20, strlen(ds18b20), "{Id:%x, Temperature:%f}", &t->ds18b20_id, &t->ds18b20_temp);
		free(ds18b20);
		xdebug("TASMOTA sensor DS18B20 id %d, %.1f °C", t->ds18b20_id, t->ds18b20_temp);
	}

	if (bh1750) {
		json_scanf(bh1750, strlen(bh1750), "{Illuminance:%d}", &t->bh1750_lux);
		free(bh1750);
		xdebug("TASMOTA sensor BH1750 %d lux", t->bh1750_lux);
	}

	if (bmp280) {
		json_scanf(bmp280, strlen(bmp280), "{Temperature:%f, Pressure:%f}", &t->bmp280_temp, &t->bmp280_baro);
		free(bmp280);
		xdebug("TASMOTA sensor BMP280 %.1f °C, %.1f hPa", t->bmp280_temp, t->bmp280_baro);
	}

	if (bmp085) {
		json_scanf(bmp085, strlen(bmp085), "{Temperature:%f, Pressure:%f}", &t->bmp085_temp, &t->bmp085_baro);
		free(bmp085);
		xdebug("TASMOTA sensor BMP085 %.1f °C, %.1f hPa", t->bmp085_temp, t->bmp085_baro);
	}

	if (sht3x) {
		json_scanf(sht3x, strlen(sht3x), "{Temperature:%f, Humidity:%f, DewPoint:%f}", &t->sht31_temp, &t->sht31_humi, &t->sht31_dew);
		free(sht3x);
		xdebug("TASMOTA sensor SHT3X %.1f °C, humidity %.1f %, dewpoint %.1f °C", t->sht31_temp, t->sht31_humi, t->sht31_dew);
	}

	if (htu21) {
		json_scanf(htu21, strlen(htu21), "{Temperature:%f, Humidity:%f, DewPoint:%f}", &t->htu21_temp, &t->htu21_humi, &t->htu21_dew);
		free(htu21);
		xdebug("TASMOTA sensor HTU21 %.1f °C, humidity %.1f %, dewpoint %.1f °C", t->htu21_temp, t->htu21_humi, t->htu21_dew);
	}

	if (aht2x) {
		json_scanf(aht2x, strlen(aht2x), "{Temperature:%f, Humidity:%f, DewPoint:%f}", &t->aht2x_temp, &t->aht2x_humi, &t->aht2x_dew);
		free(aht2x);
		xdebug("TASMOTA sensor AHT2X %.1f °C, humidity %.1f %, dewpoint %.1f °C", t->aht2x_temp, t->aht2x_humi, t->aht2x_dew);
	}

	if (gp8403) {
		json_scanf(gp8403, strlen(gp8403), "{vc0:%d, vc1:%d, pc0:%d, pc1:%d}", &t->gp8403_vc0, &t->gp8403_vc1, &t->gp8403_pc0, &t->gp8403_pc1);
		free(gp8403);
		xdebug("TASMOTA sensor GP8403 vc0=%d vc1=%d, pc0=%d pc1=%d", t->gp8403_vc0, t->gp8403_vc1, t->gp8403_pc0, t->gp8403_pc1);
	}

	if (sgp30) {
		json_scanf(sgp30, strlen(sgp30), "{eCO2:%d, TVOC:%d}", &t->sgp30_eco2, &t->sgp30_tvoc);
		free(sgp30);
		xdebug("TASMOTA sensor SGP30 eCO2=%d TVOC=%d", t->sgp30_eco2, t->sgp30_tvoc);
	}

	// disable i2cdriver69, enable i2cdriver82
	if (sgp41) {
		json_scanf(sgp41, strlen(sgp41), "{NOx:%d, TVOC:%d}", &t->sgp41_nox, &t->sgp41_tvoc);
		free(sgp41);
		xdebug("TASMOTA sensor SGP41 NOx=%d TVOC=%d", t->sgp41_nox, t->sgp41_tvoc);
	}
}

// TODO idee: in module init() tasmota_hook(&update) aufrufen, update ist ein zeiger auf lokale funktion:
// static void solar_update(tasmota_t *t);
// tasmota hält eine liste mit allen hook funktionen und ruft alle nach einem dispatch_* nacheinander auf

static int dispatch_status(tasmota_t *t, const char *message, size_t msize) {
	scan_power(t, message, msize);

	char *sns = NULL;
	json_scanf(message, msize, "{StatusSNS:%Q}", &sns);
	if (sns) {
		scan_sensor(t, sns, strlen(sns));
		free(sns);
	}

#ifdef SOLAR
		// forward to solar dispatcher
		solar_tasmota(t);
#endif

	return 0;
}

static int dispatch_state(tasmota_t *t, const char *message, size_t msize) {
	scan_power(t, message, msize);

#ifdef SOLAR
		// forward to solar dispatcher
		solar_tasmota(t);
#endif

	return 0;
}

static int dispatch_sensor(tasmota_t *t, const char *message, size_t msize) {
	scan_sensor(t, message, msize);

#ifdef SOLAR
		// forward to solar dispatcher
		solar_tasmota(t);
#endif

	return 0;
}

static int dispatch_power(tasmota_t *t, unsigned int relay, unsigned int power) {
	update_power(t, relay, power);

#ifdef SOLAR
		// forward to solar dispatcher
		solar_tasmota(t);
#endif

	return 0;
}

static void dispatch_button(tasmota_t *t, int idx, const char *message, size_t msize) {
	char fmt[32], a[5];

	for (int i = 0; i < 8; i++) {
		snprintf(fmt, 32, "{Switch%d:%%Q}", i);
		char *sw = NULL;

		if (json_scanf(message, msize, fmt, &sw)) {

			// Shelly1+2
			if (!strcmp(ON, sw))
				trigger(t, i, 1);
			else if (!strcmp(OFF, sw))
				trigger(t, i, 0);
			else {

				// Shelly4
				if (json_scanf(sw, strlen(sw), "{Action:%s}", &a)) {
					if (!strcmp(ON, a))
						trigger(t, i, 1);
					else
						trigger(t, i, 0);
				}
			}
			free(sw);
		}
	}
}

static void handle_pcf8574_button(unsigned int key) {
	switch (key) {
#ifdef MPD
	case 0:
		return mpd_handle(KEY_PAUSE);
	case 1:
		return mpd_handle(KEY_VOLUMEDOWN);
	case 2:
		return mpd_handle(KEY_VOLUMEUP);
	case 3:
		return mpd_handle(KEY_NEXTSONG);
	case 4:
		return mpd_handle(KEY_MACRO);
#endif
#ifdef LEDSTRIP
	case 5:
		return (void) (shift ? ledstrip_blink_blue(3) : openbeken_power_toggle(LICHT_TISCH));
	case 6:
		return (void) (shift ? ledstrip_blink_red(3) : ledstrip_toggle());
		break;
#endif
	default:
	}
}

static int dispatch_result(tasmota_t *t, const char *message, size_t msize) {
	char *rf = NULL, *pcf8574 = NULL;

	// 433 MHz RFrecv
	json_scanf(message, msize, "{RfReceived:%Q}", &rf);
	if (rf) {
		unsigned int data, bits, proto, pulse;

		json_scanf(rf, strlen(rf), "{Data:%x, Bits:%d, Protocol:%d, Pulse:%d}", &data, &bits, &proto, &pulse);
		free(rf);

		if (bits < 16 || (data & 0xffff) == 0xffff) {
			xdebug("TASMOTA RF noise data=0x%x bits=%d protocol=%d pulse=%d", data, bits, proto, pulse);
			return 0;
		}

		if (data == DOORBELL) {
			notify("Ding", "Dong", "ding-dong.wav", 'r');
			return 0;
		}

		if (bits == 28)
			return flamingo(data);

		xlog("TASMOTA unknown RF received data=0x%x bits=%d protocol=%d pulse=%d", data, bits, proto, pulse);
	}

	// scan for PCF8574 port expander button press
	json_scanf(message, msize, "{PCF8574-1_INP:%Q}", &pcf8574);
	if (pcf8574) {
		unsigned int k = 0, v = 0;

		sscanf(pcf8574, "{\"D%d\":%d}", &k, &v);
		free(pcf8574);

		xdebug("TASMOTA PCF8574 handle key %d", k);
		if (k == 7)
			shift = v;
		else if (v)
			handle_pcf8574_button(k);
	}

	return 0;
}

static int dispatch_lwt(tasmota_t *t, const char *message, size_t msize) {
	if (!strcmp(ONLINE, message))
		t->online = 1;

	if (!strcmp(OFFLINE, message))
		t->online = 0;

	xlog("TASMOTA %06X name=%s lwt=%s", t->id, t->name, t->online ? ONLINE : OFFLINE);
	return 0;
}

static int dispatch_tele(tasmota_t *t, const char *suffix, int idx, const char *message, size_t msize) {
	if (!strcmp("STATE", suffix))
		return dispatch_state(t, message, msize);

	if (!strcmp("RESULT", suffix))
		return dispatch_result(t, message, msize);

	if (!strcmp("SENSOR", suffix))
		return dispatch_sensor(t, message, msize);

	if (!strcmp("LWT", suffix))
		return dispatch_lwt(t, message, msize);

	return 0;
}

static int dispatch_cmnd(tasmota_t *t, const char *suffix, int idx, const char *message, size_t msize) {
	return 0;
}

static int dispatch_stat(tasmota_t *t, const char *suffix, int idx, const char *message, size_t msize) {
	if (!strcmp("STATUS", suffix))
		return dispatch_status(t, message, msize);

	if (!strcmp("RESULT", suffix))
		return dispatch_result(t, message, msize);

	// power state results
	if (!strcmp("POWER", suffix))
		return dispatch_power(t, idx, MESSAGE_ON);

	// PIR motion detection sensors - tasmota configuration:
	// SwitchMode1 1
	// SwitchTopic 0
	// Rule1 on Switch1#state=1 do publish stat/%topic%/PIR1 ON endon on Switch1#state=0 do Publish stat/%topic%/PIR1 OFF endon
	// Rule1 1
//	if (id == DEVKIT1 && !strcmp(suffix, "PIR") && idx == 1 && MESSAGE_ON)
//		return notify("motion", "devkit1", "au.wav", 0);
	LOCALTIME
	if (t->id == CARPORT && !strcmp("PIR", suffix) && idx == 1 && MESSAGE_ON) {
		int skip1 = t->bh1750_lux > LUX_NOTIFY;
		int skip2 = 10 <= now->tm_hour && now->tm_hour < 15;
		int skip3 = 0;
		if (skip1 || skip2 || skip3)
			xdebug("TASMOTA suppress carport motion notify lux=%d hour=%d", t->bh1750_lux, now->tm_hour);
		else
			notify("motion", "carport", "au.wav", 0);
		return 0;
	}

	// scan for shutter position results
	char *shutter = NULL;
	json_scanf(message, msize, "{Shutter1:%Q}", &shutter);
	if (shutter) {
		int i = 0;
		if (json_scanf(shutter, strlen(shutter), "{Position:%d}", &i))
			update_shutter(t, i);
		free(shutter);
	}

	// TASMOTA B20670 topic('stat/B20670/RESULT') = {"Switch3":{"Action":"ON"}}
	dispatch_button(t, idx, message, msize);

	return 0;
}

static int dispatch_discovery(const char *topic, uint16_t tsize, const char *message, size_t msize) {
	char c1[BUF32], c2[BUF32], c3[BUF32], c4[BUF32], *name = NULL;

	sscanf(topic, "%7s/%9s/%12s/%30s", c1, c2, c3, c4);
	long int mac = strtol(c3, NULL, 16);
	unsigned int id = mac & 0xFFFFFF;
	tasmota_t *t = get_by_id(id);

	// xdebug("TASMOTA discovery c1=%s c2=%s c3=%s c4=%s", c1, c2, c3, c4);
	if (ends_with("config", topic, tsize)) {
		json_scanf(message, msize, "{hn:%Q}", &name);
		t->name = name;
		t->online = 1;
		xlog("TASMOTA discovery id=%06X name=%s", t->id, t->name);
	}
//	} else if (ends_with("sensors", topic, tsize))
//		scan_sensor(t, message, msize);

	return 0;
}

// topic('tele/7ECDD0/SENSOR1') = {"Time":"2024-05-24T10:23:02","Switch1":"OFF"}
//        ^    ^      ^     ^
//        |    |      |     |
//        |    |      |     -- index
//        |    |      -------- suffix
//        |    --------------- id
//        -------------------- prefix
// TODO use sscanf
static void split(const char *topic, size_t size, unsigned int *id, char *prefix, char *suffix, unsigned int *idx) {
	int slash1 = 0, slash2 = 0;
	*id = *idx = 0;

	// check size
	if (size > (PREFIX_LEN + SUFFIX_LEN + 6 + 2))
		return xlog("TASMOTA topic size exceeds buffer");

	// find the two slashes
	for (int i = 0; i < size; i++)
		if (topic[i] == '/') {
			if (!slash1)
				slash1 = i;
			else if (!slash2)
				slash2 = i;
		}

	// prefix
	if (slash1) {
		memcpy(prefix, topic, slash1);
		prefix[slash1] = '\0';
	}

	// id
	if (slash1 && slash2 && ((slash2 - slash1) == 7)) {
		char idc[7];
		memcpy(idc, &topic[slash1 + 1], 6);
		idc[6] = '\0';
		*id = (unsigned int) strtol(idc, NULL, 16);
	}

	// suffix
	if (slash2) {
		int len = size - slash2 - 1;
		memcpy(suffix, &topic[slash2 + 1], len);
		suffix[len] = '\0';

		// index
		len--;
		while (len > 0 && suffix[len] >= '0' && suffix[len] <= '9') {
			if (!*idx)
				*idx = suffix[len] - '0';
			suffix[len] = '\0';
			len--;
		}
	}
}

// handle a subscribed mqtt message
int tasmota_dispatch(const char *topic, uint16_t tsize, const char *message, size_t msize) {
	unsigned int id, idx;
	char prefix[PREFIX_LEN], suffix[SUFFIX_LEN];

	// raw topic + raw message
//	if (is_debug()) {
//		char *t = make_string(topic, tsize);
//		char *m = make_string(message, msize);
//		xdebug("TASMOTA %06X topic('%s') = %s", id, t, m);
//		free(t);
//		free(m);
//	}

	// discovery
	if (starts_with(TOPIC_TASMOTA SLASH DISCOVERY, topic, tsize))
		return dispatch_discovery(topic, tsize, message, msize);

	split(topic, tsize, &id, prefix, suffix, &idx);
	if (!id)
		return 0;

	// split topic + raw message
	if (is_debug()) {
		char *m = make_string(message, msize);
		xdebug("TASMOTA id=%06X prefix=%s suffix=%s index=%d message=%s", id, prefix, suffix, idx, m);
		free(m);
	}

	tasmota_t *t = get_by_id(id);
	t->online = 1;

	// TELE
	if (!strcmp(TOPIC_TELE, prefix))
		return dispatch_tele(t, suffix, idx, message, msize);

	// CMND
	if (!strcmp(TOPIC_CMND, prefix))
		return dispatch_cmnd(t, suffix, idx, message, msize);

	// STAT
	if (!strcmp(TOPIC_STAT, prefix))
		return dispatch_stat(t, suffix, idx, message, msize);

	return 0;
}

// execute openbeken POWER TOGGLE command via mqtt publish
int openbeken_power_toggle(unsigned int id) {
	if (!id)
		return 0;

	char topic[TOPIC_LEN], message[8];
	snprintf(topic, TOPIC_LEN, "cmnd/%08X/power", id);
	snprintf(message, 8, "TOGGLE");

	xlog("TASMOTA %08X power TOGGLE", id);
	return publish(topic, message, 0);
}

// execute openbeken POWER command via mqtt publish
int openbeken_power(unsigned int id, int p) {
	if (!id)
		return 0;

	char topic[TOPIC_LEN], message[8];
	snprintf(topic, TOPIC_LEN, "cmnd/%08X/power", id);
	snprintf(message, 8, "%s", p ? ON : OFF);

	xlog("TASMOTA %08X power %s", id, message);
	return publish(topic, message, 0);
}

// execute openbeken COLOR command via mqtt publish
int openbeken_color(unsigned int id, int r, int g, int b) {
	if (!id)
		return 0;

	r &= 0xff;
	g &= 0xff;
	b &= 0xff;

	char topic[TOPIC_LEN], message[12];
	snprintf(topic, TOPIC_LEN, "cmnd/%08X/color", id);
	snprintf(message, 12, "%02x%02x%02x", r, g, b);

	xlog("TASMOTA %08X color %s", id, message);
	return publish(topic, message, 0);
}

// execute openbeken DIMMER command via mqtt publish
int openbeken_dimmer(unsigned int id, int d) {
	if (!id)
		return 0;

	if (d > 100)
		d = 100;

	char topic[TOPIC_LEN], message[12];
	snprintf(topic, TOPIC_LEN, "cmnd/%08X/dimmer", id);
	snprintf(message, 12, "%d", d);

	xlog("TASMOTA %08X dimmer %s", id, message);
	return publish(topic, message, 0);
}

// execute openbeken SET command via mqtt publish
int openbeken_set(unsigned int id, int channel, int value) {
	if (!id)
		return 0;

	if (value > 100)
		value = 100;

	char topic[TOPIC_LEN], message[12];
	snprintf(topic, TOPIC_LEN, "%08X/%d/set", id, channel);
	snprintf(message, 12, "%d", value);

	xlog("TASMOTA %08X channel %d value %s", id, channel, message);
	return publish(topic, message, 0);
}

// execute tasmota STATUS command to get actual status
int tasmota_status_ask(unsigned int id, int status) {
	if (!id)
		return 0;

	char topic[TOPIC_LEN], message[4];
	snprintf(topic, TOPIC_LEN, "cmnd/%6X/STATUS", id);
	snprintf(message, 4, "%d", status);
	xlog("TASMOTA %06X asking status %d", id, status);
	return publish(topic, message, 0);
}

// execute tasmota POWER command to get actual state
int tasmota_power_ask(unsigned int id, int relay) {
	if (!id)
		return 0;

	char topic[TOPIC_LEN];
	if (relay)
		snprintf(topic, TOPIC_LEN, "cmnd/%6X/POWER%d", id, relay);
	else
		snprintf(topic, TOPIC_LEN, "cmnd/%6X/POWER", id);
	xlog("TASMOTA %06X asking power state of relay %d", id, relay);
	return publish(topic, 0, 0);
}

// execute tasmota POWER ON/OFF command via mqtt publish
int tasmota_power(unsigned int id, int relay, int power) {
	if (!id)
		return 0;

	char topic[TOPIC_LEN];
	if (relay)
		snprintf(topic, TOPIC_LEN, "cmnd/%6X/POWER%d", id, relay);
	else
		snprintf(topic, TOPIC_LEN, "cmnd/%6X/POWER", id);

	tasmota_t *t = get_by_id(id);
	if (!t->online)
		xlog("TASMOTA %06X offline? Try power anyway", t->id);
	if (power) {
		// start timer if configured
		const tasmota_config_t *sc = get_config(id);
		if (sc && sc->timer) {
			t->timer = sc->timer;
			xlog("TASMOTA %06X started timer %d", t->id, t->timer);
		}
		xlog("TASMOTA %06X switching relay %d %s", id, relay, ON);
		return publish(topic, ON, 0);
	} else {
		xlog("TASMOTA %06X switching relay %d %s", id, relay, OFF);
		return publish(topic, OFF, 0);
	}
}

int tasmota_power_on(unsigned int id) {
	return tasmota_power(id, 0, 1);
}

int tasmota_power_off(unsigned int id) {
	return tasmota_power(id, 0, 0);
}

// execute tasmota shutter up/down
int tasmota_shutter(unsigned int id, unsigned int target) {
	if (target == SHUTTER_POS)
		return backlog(id, "ShutterPosition");

	tasmota_t *t = get_by_id(id);
	if (!t->online)
		xlog("TASMOTA %06X offline? Try shutter anyway", t->id);
	if (target == SHUTTER_DOWN && t->position != SHUTTER_DOWN)
		return backlog(id, "ShutterClose");

	if (target == SHUTTER_UP && t->position != SHUTTER_UP)
		return backlog(id, "ShutterOpen");

	char value[20];
	snprintf(value, 20, "ShutterPosition %d", target);
	return backlog(id, value);
}

int tasmota_xmas(int power) {
	// check tasmota-config.h
	for (int i = 0; i < ARRAY_SIZE(tasmota_config_xmas); i++) {
		const tasmota_config_t *tcx = &tasmota_config_xmas[i];
		tasmota_power(tcx->id, tcx->relay, power);
	}

#ifdef LEDSTRIP
	power ? ledstrip_mode_fade() : ledstrip_off();
#endif

	return 0;
}

void tasmota_lcd_print(const char *title, const char *text) {
	if (title)
		strncpy(lcd_title, title, BUF32);
	else
		*lcd_title = 0;

	if (text)
		strncpy(lcd_text, text, BUF32);
	else
		*lcd_text = 0;

	lcd_overflow = strlen(title) > LCD_COLS || strlen(text) > LCD_COLS;
	lcd_timer_old = lcd_timer;
	lcd_timer = LCD_TIMER;
}

tasmota_t* tasmota_get_by_id(unsigned int id) {
	tasmota_t *t = tasmota;
	while (t) {
		if (id == t->id)
			return t;
		t = t->next;
	}
	return 0;
}

tasmota_t* tasmota_get_by_name(const char *name) {
	tasmota_t *t = tasmota;
	while (t) {
		if (!strcmp(name, t->name))
			return t;
		t = t->next;
	}
	return 0;
}

static void loop() {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL))
		return xlog("Error setting pthread_setcancelstate");

	while (1) {
		sleep(1);
		LOCALTIME

		// decrease timers and switch off if timer reached 0
		timers();

		// display title+text on lcd
		if (lcd_timer)
			lcd();

		// air quality every 15 minutes
		if (now->tm_min % 15 == 0 && now->tm_sec == 0)
			air_quality();
	}
}

static int init() {
	lcd_timer = lcd_timer_old = lcd_overflow = 0;
	return 0;
}

static void stop() {
}

MCP_REGISTER(tasmota, 8, &init, &stop, &loop, NULL);
