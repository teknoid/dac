#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

#include <linux/input-event-codes.h>

#include "dac.h"
#include "utils.h"
#include "mcp.h"

#ifndef MIXER
#define MIXER	"/usr/bin/amixer -q set Master"
#endif

// local memory and global pointer
static dac_state_t dac_state;
dac_state_t *dac = &dac_state;

void dac_on() {

#ifdef GPIO_POWER
	gpio_set(GPIO_POWER, 1);
#endif

	dac->dac_power = 1;
	xlog("DAC switched on");
}

void dac_off() {

#ifdef GPIO_POWER
	gpio_set(GPIO_POWER, 0);
#endif

	xlog("DAC switched off");
	dac->dac_power = 0;
}

void dac_volume_up() {
	system(MIXER" 2%+");
	xlog("DAC vol++");
}

void dac_volume_down() {
	system(MIXER" 2%-");
	xlog("DAC vol--");
}

void dac_mute() {
	system(MIXER" mute");
	dac->dac_mute = 1;
	xlog("DAC MUTE");
}

void dac_unmute() {
	system(MIXER" unmute");
	dac->dac_mute = 0;
	xlog("DAC UNMUTE");
}

void dac_source(int source) {
	xlog("DAC dac_source");
}

void dac_handle(int c) {
}

static int init() {
#ifdef GPIO_POWER
	mcp->dac_power = gpio_configure(GPIO_POWER, 1, 0, -1);
	xlog("DAC power is %s", mcp->dac_power ? "ON" : "OFF");
#endif

	return 0;
}

static void stop() {
}

MCP_REGISTER(dac, 3, &init, &stop, NULL, NULL);
