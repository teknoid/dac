#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include "ledstrip.h"
#include "tasmota.h"
#include "i2c-lcd.h"
#include "target.h"
#include "utils.h"
#include "mqtt.h"

static time_t last_notify;

void notify(const char *title, const char *text, const char *sound, const char color) {
	char command[BUF256 + 1];
	ZERO(command);

	time_t now_ts = time(NULL);
	int last = now_ts - last_notify;
	last_notify = now_ts;

	xlog("NOTIFY %s / %s / %s / %c last_notify=%d", title, text, sound, color ? color : '0', last);

#ifdef NOTIFY_MQTT
	// forward notification to another MCP
	return (void) mqtt_notify(title, text, sound, color);
#endif

#ifdef TASMOTA
	// show on LCD display via Tasmota DisplayText command
	tasmota_lcd_print(title, text);
#endif

#ifdef LCD
	// show on LCD display connected via I2C
	i2c_lcd_print(title, text);
#endif

#ifdef LEDSTRIP
	// ledstrip blink
	if (color && last > 10)
		ledstrip_blink_red();
#endif

#ifdef DBUS
	// desktop notifications via DBUS
	snprintf(command, BUF256, "%s %s \"%s\" \"%s\"", DBUS, DBUS_NOTIFY_SEND, title, text);
	system(command);
#endif

#ifdef APLAY
	// play sound
	if (!EMPTY(sound) && last > 10) {
		snprintf(command, BUF256, "%s \"%s/%s\"", APLAY, APLAY_DIRECTORY, sound);
		system(command);
	}
#endif

#ifdef HANDY
	// whatever
#endif

#ifdef TOILET
	// whatever
#endif
}
