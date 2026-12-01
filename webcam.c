#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#include "sensors.h"
#include "utils.h"
#include "mcp.h"

#define WEBCAM_START			"su -c \"/server/www/webcam/webcam-start.sh\" hje"
#define WEBCAM_START_RESET		"su -c \"/server/www/webcam/webcam-start.sh reset\" hje"
#define WEBCAM_STOP				"su -c \"/server/www/webcam/webcam-stop.sh\" hje"
#define WEBCAM_STOP_TIMELAPSE	"su -c \"/server/www/webcam/webcam-stop.sh timelapse &\" hje"

// webcam off: ↑earlier, ↓later
#define WEBCAM_SUNDOWN			1

// webcam on: ↑later ↓earlier
#define WEBCAM_SUNRISE			1

static int state;

static void webcam_start() {
	system(WEBCAM_START);
	state = 1;
	xlog("WEBCAM executed %s", WEBCAM_START);
}

static void start_reset() {
	system(WEBCAM_START_RESET);
	state = 1;
	xlog("WEBCAM executed %s", WEBCAM_START_RESET);
}

static void webcam_stop() {
	system(WEBCAM_STOP);
	state = 0;
	xlog("WEBCAM executed %s", WEBCAM_STOP);
}

static void stop_timelapse() {
	system(WEBCAM_STOP_TIMELAPSE);
	state = 0;
	xlog("WEBCAM executed %s", WEBCAM_STOP_TIMELAPSE);
}

static void control() {
	LOCALTIME

	int afternoon = now->tm_hour < 12 ? 0 : 1;

	if (afternoon && state) {
		// evening and on --> check if need to switch off
		// xlog("awaiting WEBCAM_SUNDOWN at %d lux", sensor->lumi);
		if (sensor->lumi < WEBCAM_SUNDOWN) {
			xlog("WEBCAM reached SUNDOWN at %d lux", sensor->lumi);
			stop_timelapse();
		}
	}

	if (!afternoon && !state) {
		// morning and off --> check if need to switch on
		// xlog("awaiting WEBCAM_SUNRISE at %d lux", sensor->lumi);
		if (sensor->lumi > WEBCAM_SUNRISE) {
			xlog("WEBCAM reached SUNRISE at %d lux", sensor->lumi);
			start_reset();
		}
	}
}

static void startup() {
	if (sensor->lumi == UINT16_MAX) {
		xlog("WEBCAM Warning no sensor data");
		return;
	}

	// state unknown (e.g. system startup) --> check need for switching on
	if (sensor->lumi > WEBCAM_SUNRISE)
		webcam_start();
	else
		webcam_stop();
}

static void loop() {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL)) {
		xlog("Error setting pthread_setcancelstate");
		return;
	}

	// wait till network & nfs available
	sleep(15);

	while (1) {
		if (state == -1)
			startup();
		else
			control();

		sleep(60);
	}
}

static int init() {
	state = -1;
	return 0;
}

static void stop() {
	webcam_stop();
}

MCP_REGISTER(webcam, 6, &init, &stop, &loop);
