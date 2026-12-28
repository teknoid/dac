#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <signal.h>
#include <string.h>
#include <semaphore.h>
#include <math.h>

#include <modbus/modbus.h>

#include <arpa/inet.h>
#include <sys/socket.h>

#include <frozen.h>

#include "solar-common.h"
#include "tasmota.h"
#include "sensors.h"
#include "network.h"
#include "sunspec.h"
#include "utils.h"
#include "mcp.h"

// TODO rewrite
// - einlesen der device und potd config aus json
// - potd() erzeugt eine doppelt verkettete liste mit next/last und globale zeiger auf head+tail
// - rampdown: rekursiv tail->head solange <0, stealable gleich berechnen weil bleibt so
// - rampup: rekursiv head->tail solange >0, stealable gleich berechnen weil bleibt so
// - akku_stealable jede sekunde berechnen
// - response, standby und steal zyklisch wie aktuell
// - steal: so wie aktuell: 2 loops von head->tail für t und v=t+1 (damit power sofort ganz nach vorne kommt!)

// JSON files for webui
#define DSTATE_JSON				"dstate.json"
#define DEVICES_JSON			"devices.json"

#define AKKU_STANDBY			(AKKU->state == Standby)
#define AKKU_CHARGING			((AKKU->state == Auto || AKKU->state == Charge)    && AKKU->load > 0)
#define AKKU_DISCHARGING		((AKKU->state == Auto || AKKU->state == Discharge) && AKKU->load < 0)

#define OVERLOAD_STANDBY_FORCE	200
#define OVERLOAD_STANDBY		133
#define OVERLOAD_STEAL			110

#define WAIT_RAMP				5
#define WAIT_RESPONSE			6
#define WAIT_STANDBY			13
#define WAIT_THERMOSTAT			15
#define WAIT_START_CHARGE		30

#define MPPT_VOLTAGE_STANDBY	100
#define MPPT_VOLTAGE_AWAKE		200

// dstate access pointers
#define DSTATE_NOW				(&dstate_seconds[now->tm_sec])
#define DSTATE_LAST10			(&dstate_seconds[now->tm_sec > 9 ? now->tm_sec - 10 : (now->tm_sec - 10 + 60)])
#define DSTATE_LAST20			(&dstate_seconds[now->tm_sec > 19 ? now->tm_sec - 20 : (now->tm_sec - 20 + 60)])
#define DSTATE_LAST30			(&dstate_seconds[now->tm_sec > 29 ? now->tm_sec - 30 : (now->tm_sec - 30 + 60)])

#define DD						(*dd)
#define AGE(x)					(x->ts ? (unsigned int)(now_ts - x->ts) : 0)

// program of the day - choosen by mosmix forecast data
typedef struct potd_t {
	const char *name;
	device_t **devices;
} potd_t;
static potd_t *potd = 0, *potd_manual = 0;

// device ramp function signatures
static void ramp_heater(device_t *device);
static void ramp_boiler(device_t *device);
static void ramp_akku(device_t *device);

// inverters - producer
static device_t i1 = { .name = "fronius10" };
static device_t i2 = { .name = "fronius7" };

// devices - consumer
static device_t a1 = { .name = "akku",    .id = BYD_AKKU,  .r = 0, .total = 0,    .rf = &ramp_akku,   .adj = 0, .min = 100 }, *AKKU = &a1;
static device_t b1 = { .name = "boiler1", .id = BOILER1,   .r = 0, .total = 2000, .rf = &ramp_boiler, .adj = 1 };
static device_t b2 = { .name = "boiler2", .id = BOILER2,   .r = 0, .total = 2000, .rf = &ramp_boiler, .adj = 1 };
static device_t b3 = { .name = "boiler3", .id = BOILER3,   .r = 0, .total = 1800, .rf = &ramp_boiler, .adj = 1, .min = 100,  .from = 10, .to = 15 };
static device_t h1 = { .name = "tisch",   .id = INFRARED,  .r = 3, .total = 150,  .rf = &ramp_heater, .adj = 0, .min = 200,  .host = "infrared" };
static device_t h2 = { .name = "küche",   .id = INFRARED,  .r = 2, .total = 450,  .rf = &ramp_heater, .adj = 0, .min = 500,  .host = "infrared" };
static device_t h3 = { .name = "wozi",    .id = INFRARED,  .r = 1, .total = 450,  .rf = &ramp_heater, .adj = 0, .min = 500,  .host = "infrared" };
static device_t h4 = { .name = "bad1",    .id = BAD,       .r = 1, .total = 700,  .rf = &ramp_heater, .adj = 0, .min = 800,  .host = "bad", .state = Initial };
static device_t h5 = { .name = "bad2",    .id = BAD,       .r = 2, .total = 700,  .rf = &ramp_heater, .adj = 0, .min = 800,  .host = "bad", .state = Initial };
static device_t h6 = { .name = "schlaf",  .id = PLUG6,     .r = 0, .total = 450,  .rf = &ramp_heater, .adj = 0, .min = 500,  .host = "plug6" };
static device_t h7 = { .name = "heizer",  .id = PLUG9,     .r = 0, .total = 1000, .rf = &ramp_heater, .adj = 0, .min = 1200, .host = "plug9", .state = Initial };

// all (consumer) devices, needed for initialization
static device_t *DEVICES[] = { &a1, &b1, &b2, &b3, &h1, &h2, &h3, &h4, &h5, &h6, &h7, 0 };

// heat first with infrared panels
static device_t *DEVICES_INFRAR[] = { &h2, &h3, &h6, &h1, &b1, &b2, &b3, &a1, &h4, &h7, &h5, 0 };

// heat up first boilers
static device_t *DEVICES_BOILER[] = { &h1, &b1, &b2, &b3, &a1, &h2, &h3, &h6, &h4, &h7, &h5, 0 };

// steal all akku charge power
static device_t *DEVICES_GREEDY[] = { &h2, &h3, &h6, &h1, &h4, &h7, &h5, &b1, &b2, &b3, &a1, 0 };

// heaters, then akku, then boilers
static device_t *DEVICES_PLENTY[] = { &h2, &h3, &h6, &h1, &h4, &a1, &h7, &h5, &b1, &b2, &b3, 0 };

// prio on akku and boilers
static device_t *DEVICES_MODEST[] = { &a1, &b1, &b2, &b3, &h2, &h3, &h6, &h1, &h4, &h7, &h5, 0 };

// devices for BURNOUT mode
// static device_t *DEVICES_BURNOUT[] = { &h2, &h3, 0 };

// define POTDs
static const potd_t INFRAR = { .name = "INFRAR", .devices = DEVICES_INFRAR };
static const potd_t BOILER = { .name = "BOILER", .devices = DEVICES_BOILER };
static const potd_t GREEDY = { .name = "GREEDY", .devices = DEVICES_GREEDY };
static const potd_t PLENTY = { .name = "PLENTY", .devices = DEVICES_PLENTY };
static const potd_t MODEST = { .name = "MODEST", .devices = DEVICES_MODEST };

static time_t now_ts;
static struct tm now_tm, *now = &now_tm;
static int sock = 0;

// local dstate memory
static dstate_t dstate_seconds[60], dstate_current;

// global inverter pointer
device_t *inv1 = &i1, *inv2 = &i2;

// global dstate pointer
dstate_t *dstate = &dstate_current;

static device_t* get_by_name(const char *name) {
	for (device_t **dd = DEVICES; *dd; dd++)
		if (!strcmp(DD->name, name))
			return DD;
	return 0;
}

static device_t* get_by_id(unsigned int id, unsigned int relay) {
	for (device_t **dd = DEVICES; *dd; dd++)
		if (DD->id == id && DD->r == relay)
			return DD;
	return 0;
}

static void ramp_heater(device_t *heater) {
	heater->ramp_out = 0;
	if (!heater->ramp_in || heater->state == Disabled || heater->state == Initial || heater->state == Standby)
		return;

	// device is in manual mode except force
	if (heater->state == Manual && heater->power != -1)
		return;

	// heating disabled
	if (heater->state == Auto && heater->ramp_in > 0 && !GSTATE_HEATING)
		return;

	// keep on when already on
	if (heater->power == 1 && heater->ramp_in > 0)
		return;

	// keep off when already off
	if (heater->power == 0 && heater->ramp_in <= 0)
		return;

	// no ramp up when interlock device is powered up
	if (heater->power == 0 && heater->ramp_in > 0 && heater->interlock && heater->interlock->power)
		return;

	// not enough power available to switch on
	int min = heater->min && heater->state == Auto ? heater->min : heater->total;
	if (heater->ramp_in > 0 && heater->ramp_in < min)
		return;

	// transform ramp into power on/off
	heater->power = heater->ramp_in > 0 ? 1 : 0;
	xdebug("SOLAR switching %s %s", heater->name, heater->power ? "ON" : "OFF");

#ifdef TASMOTA
	tasmota_power(heater->id, heater->r, heater->power);
#endif

	// update power values
	dstate->flags |= FLAG_ACTION;
	dstate->lock = WAIT_RAMP;
	heater->response = WAIT_RESPONSE;
	heater->ramp_out = heater->power ? heater->total : heater->total * -1;
	heater->load = heater->power ? heater->total : 0;
	// xlog("HEATER %s ramp_in=%d ramp_out=%d", heater->name, heater->ramp_in, heater->ramp_out);

	// store phase power to detect response
	heater->l1p = pstate->l1p;
	heater->l2p = pstate->l2p;
	heater->l3p = pstate->l3p;
}

// echo p:0:0 | socat - udp:boiler3:1975
// for i in `seq 1 10`; do let j=$i*10; echo p:$j:0 | socat - udp:boiler1:1975; sleep 1; done
static void ramp_boiler(device_t *boiler) {
	boiler->ramp_out = 0;
	if (!boiler->ramp_in || boiler->state == Disabled || boiler->state == Initial || boiler->state == Standby)
		return;

	// device is in manual mode except force
	if (boiler->state == Manual && boiler->power != -1)
		return;

	// cannot send UDP if we don't have an IP
	if (!boiler->addr)
		return;

	// already full up
	if (boiler->power == 100 && boiler->ramp_in > 0)
		return;

	// already full down
	if (boiler->power == 0 && boiler->ramp_in < 0)
		return;

	// no ramp up when interlock device is powered up
	if (boiler->power == 0 && boiler->ramp_in > 0 && boiler->interlock && boiler->interlock->power)
		return;

	// not enough to start up - electronic thermostat struggles at too less power
	if (boiler->power == 0 && boiler->state == Auto && boiler->ramp_in < boiler->min)
		return;

	// power steps
	int step = boiler->ramp_in * 100 / boiler->total;
	if (boiler->ramp_in < 0 && (boiler->ramp_in < step * boiler->total / 100))
		step -= 1; // one step more when not enough
	if (!step)
		return;

	// 2/3 when boiler switching on first time because of cold resistance
	if (boiler->power == 0 && step > 0)
		step = step * 2 / 3;

	// -100..100
	HICUT(step, 100)
	LOCUT(step, -100)

	// transform power into 0..100%
	int power = boiler->power + step;
	if (boiler->power == -1)
		power += 1; // force

	// electronic thermostat - leave boiler alive when in AUTO mode
	int min = boiler->min && boiler->state == Auto && !GSTATE_FORCE_OFF ? boiler->min * 100 / boiler->total : 0;
	HICUT(power, 100)
	LOCUT(power, min)

	// charging boilers only between configured FROM / TO
	if (boiler->from && boiler->to && boiler->state != Manual) {
		int in_time = now->tm_hour >= boiler->from && now->tm_hour < boiler->to;
		if (!in_time) {
			power = 0;
			boiler->state = Standby;
		}
	}

	// no update needed
	if (power == boiler->power)
		return;

	// send UDP message to device
	char message[16];
	snprintf(message, 15, "p:%d:%d", power, 0);

	if (step < 0)
		xdebug("SOLAR ramp↓ %s step %d UDP %s", boiler->name, step, message);
	else
		xdebug("SOLAR ramp↑ %s step +%d UDP %s", boiler->name, step, message);

#ifndef SOLAR_MAIN
	// write IP and port into sockaddr structure
	struct sockaddr_in sock_addr_in = { 0 };
	sock_addr_in.sin_family = AF_INET;
	sock_addr_in.sin_port = htons(1975);
	sock_addr_in.sin_addr.s_addr = inet_addr(boiler->addr);
	struct sockaddr *sa = (struct sockaddr*) &sock_addr_in;

	int ret = sendto(sock, message, strlen(message), 0, sa, sizeof(*sa));
	if (ret < 0)
		return xlog(0, "Sendto failed on %s %s", boiler->addr, strerror(ret));
#endif

	// update power values
	dstate->flags |= FLAG_ACTION;
	dstate->lock = boiler->power ? WAIT_RAMP : boiler->min ? WAIT_THERMOSTAT : WAIT_RAMP; // electronic thermostat takes more time at startup
	boiler->response = boiler->power ? WAIT_RESPONSE : WAIT_THERMOSTAT;
	boiler->ramp_out = boiler->power ? (power - boiler->power) * boiler->total / 100 : boiler->ramp_in; // no forward ramp at startup
	boiler->load = power * boiler->total / 100;
	boiler->power = power;
	// xlog("BOILER %s ramp_in=%d ramp_out=%d", boiler->name, boiler->ramp_in, boiler->ramp_out);

	// store phase power to detect response
	boiler->l1p = pstate->l1p;
	boiler->l2p = pstate->l2p;
	boiler->l3p = pstate->l3p;
}

static void ramp_akku(device_t *akku) {
	akku->ramp_out = 0;

	// akku ramps up and down itself - emulating ramp behavior

	// ramp down request
	if (akku->ramp_in < 0) {

		// akku can max. ramp down current charge power
		if (AKKU_CHARGING) {
			akku->ramp_out = akku->ramp_in < akku->load * -1 ? akku->load * -1 : akku->ramp_in;
			if (akku->min && akku->load < akku->min)
				akku->ramp_out = 0; // keep a little bit charging - forward ramp down request
			xdebug("SOLAR akku ramp↓ power=%d load=%d ramp=%d", akku->ramp_in, akku->load, akku->ramp_out);
		}
	}

	// ramp up request
	if (akku->ramp_in > 0) {

		// set to standby when full or charging not indicated
		if (gstate->soc == 1000 || !GSTATE_CHARGE_AKKU) {
			akku_standby(akku);
			return;
		}

		// akku is charging
		if (AKKU_CHARGING) {
			// akku already consumes all mppt1+mppt2 pv
			if (pstate->ac1 <= 0)
				return;
			// TODO akku is saturated
			if (pstate->akku < -4700)
				return;
			// all mppt1+mppt2 up to maximum
			int max = pstate->mppt1p + pstate->mppt2p;
			HICUT(max, akku->total)
			int remain = max - akku->load;
			// akku draws more than mppt1+mppt2 when negative
			LOCUT(remain, 0)
			akku->ramp_out = akku->ramp_in;
			HICUT(akku->ramp_out, remain)
			if (akku->min && akku->load < akku->min)
				akku->ramp_out = akku->min; // keep a little bit charging - consume more to stop ramp up request
			xlog("SOLAR akku ramp↑ power=%d load=%d max=%d remain=%d ramp=%d", akku->ramp_in, akku->load, max, remain, akku->ramp_out);
			return;
		}

		// akku is manually controlled
		if (akku->flags & FLAG_MANUAL)
			return;

		// start charging, set mode to CHARGE if limit is given or AUTO when not
		int ret = akku->climit ? akku_charge(akku) : akku_auto(akku);
		if (!ret) {
			dstate->flags |= FLAG_ACTION;
			dstate->lock = WAIT_START_CHARGE; // akku initially claws all pv power regardless of load -> wait for balancing
			akku->ramp_out = akku->ramp_in; // catch all
		}
	}
}

// call device specific ramp_xxx() function
static void ramp_device(device_t *d) {
	if (!d)
		return;
	(d->rf)(d);
}

// toggle full power of a device and set into MANUAL mode
static void toggle_device(device_t *d) {
	if (!d)
		return;
	xlog("SOLAR toggle id=%06X relay=%d power=%d load=%d name=%s", d->id, d->r, d->power, d->load, d->name);
	d->ramp_in = !d->power ? d->total : d->total * -1;
	d->state = Manual; // set into manual mode
	d->power = -1; // force update
	(d->rf)(d);
}

static void json() {
	store_array_json(dstate, DSTATE_SIZE, DSTATE_HEADER, RUN SLASH DSTATE_JSON);

	FILE *fp = fopen(RUN SLASH DEVICES_JSON, "wt");
	if (!fp)
		return;

	int i = 0;
	fprintf(fp, "{\"potd\":\"%s\",", potd->name);
	fprintf(fp, "\"devices\":[");
	for (device_t **dd = potd->devices; *dd; dd++) {
		unsigned int age = AGE(DD);
		if (i++)
			fprintf(fp, ",");
#define DEVICE_TEMPLATE	"{\"id\":\"%06X\", \"r\":\"%d\", \"name\":\"%s\", \"host\":\"%s\", \"state\":%d, \"power\":%d, \"flags\":%d, \"total\":%d, \"load\":%d, \"steal\":%d, \"age\":%d}"
		fprintf(fp, DEVICE_TEMPLATE, DD->id, DD->r, DD->name, DD->host, DD->state, DD->power, DD->flags, DD->total, DD->load, DD->steal, age);
	}
	fprintf(fp, "]}");

	fflush(fp);
	fclose(fp);
}

static void print_dstate() {
	char line[BUF256 * 2], value[BUF16 + 1]; // 256 is not enough due to color escape sequences!!!

	strcpy(line, "DSTATE ");
	snprintf(APPEND(line), BUF32, BYTE2BIN_PATTERN16, BYTE2BIN16(dstate->flags));
	snprintf(APPEND(line), BUF16, " CLimit:%d", AKKU->climit);
	snprintf(APPEND(line), BUF16, " DLimit:%d", AKKU->climit);
	if (GSTATE_ONLINE) {
		snprintf(APPEND(line), BUF16, " CLoad:%d", dstate->cload);
		snprintf(APPEND(line), BUF16, " RLoad:%d", dstate->rload);
		snprintf(APPEND(line), BUF16, " Ramp:%d", dstate->ramp);
		snprintf(APPEND(line), BUF16, " Steal:%d", dstate->steal);
	}
	strcat(line, "   ");
	for (device_t **dd = potd->devices; *dd; dd++) {
		switch (DD->state) {
		case Disabled:
			snprintf(value, BUF16, " .");
			break;
		case Initial:
			snprintf(value, BUF16, " i");
			break;
		case Standby:
			snprintf(value, BUF16, " S");
			break;
		case Manual:
			snprintf(value, BUF16, " %c", DD->power ? 'M' : 'm');
			break;
		case Auto:
			if (DD == AKKU) {
				snprintf(value, BUF16, " A");
			} else if (DD->adj) {
				if (DEV_RESPONSE(DD))
					snprintf(value, BUF16, " %3d!", DD->power);
				else
					snprintf(value, BUF16, " %3d", DD->power);
			} else {
				if (DD->power == 1)
					snprintf(value, BUF16, " %c", DEV_RESPONSE(DD) ? 'X' : 'x');
				else if (DD->power == 0)
					snprintf(value, BUF16, " %c", '_');
				else
					snprintf(value, BUF16, " %d", DD->power);
			}
			break;
		case Charge:
			snprintf(value, BUF16, " C");
			break;
		case Discharge:
			snprintf(value, BUF16, " D");
			break;
		default:
			snprintf(value, BUF16, " ?");
			break;
		}
		strcat(line, value);
	}

	strcat(line, "   potd:");
	strcat(line, potd->name);
	if (dstate->lock)
		snprintf(APPEND(line), BUF16, "   Lock:%d", dstate->lock);

	xlog(line);
}

static int select_program(const potd_t *p) {
	if (potd == p)
		return 0; // no change

	xlog("SOLAR selecting %s program of the day", p->name);
	potd = (potd_t*) p;
	dstate->lock = WAIT_RAMP;

	return 0;
}

// choose program of the day
static int choose_program() {
	int acx1 = params->akku_capacity, acx2 = acx1 * 2, acx3 = acx1 * 3;

	// manual override
	if (potd_manual)
		return select_program(potd_manual);

	// summer or enough pv
	if (SUMMER || gstate->today > acx3 || gstate->eod > acx2)
		return select_program(&PLENTY);

	// charging akku has priority
	if (GSTATE_PRIO_AKKU)
		return select_program(&MODEST);

	// PV less than akku capacity - heat with infrared panels before noon, heat boilers afternoon
	if (gstate->today < acx1)
		return now->tm_hour < 13 ? select_program(&INFRAR) : select_program(&BOILER);

	// tomorrow more than today
	if (gstate->tomorrow > gstate->today)
		return select_program(&GREEDY);

	// enough PV available to survive + heating
	return select_program(&PLENTY);
}

static void offline() {
	xdebug("SOLAR dispatcher offline");

	// device loop
	for (device_t **dd = DEVICES; *dd; dd++) {
		if (DD == AKKU)
			continue;

		// switch off
		DD->ramp_in = DD->total * -1;
		ramp_device(DD);

		// clear flags
		DD->flags = 0;
	}

	// clear dstate
	ZEROP(dstate);

	// akku is manually controlled
	if (AKKU->flags & FLAG_MANUAL)
		return;

	// update discharge limit or set to AUTO
	if (AKKU_DISCHARGING)
		AKKU->dlimit ? akku_discharge(AKKU) : akku_auto(AKKU);

	// enable discharge if we have grid download
	if (gstate->soc > 100 && !AKKU_DISCHARGING && GSTATE_GRID_DLOAD)
		akku_discharge(AKKU);

	// go not below 10% in winter to avoid forced charging from grid
	if (gstate->soc < 100 && WINTER) {
		akku_standby(AKKU);
		if (now->tm_hour > 12 && pstate->mppt1v < MPPT_VOLTAGE_STANDBY && pstate->mppt2v < MPPT_VOLTAGE_STANDBY)
			inverter_off();
	}
}

static void online() {
	xdebug("SOLAR dispatcher online");

	// device loop
	for (device_t **dd = DEVICES; *dd; dd++) {
		if (DD == AKKU)
			continue;

		// reset FLAG_STANDBY_CHECKED on permanent OVERLOAD_STANDBY_FORCE
		if (dstate->rload > OVERLOAD_STANDBY_FORCE && DSTATE_LAST10->rload > OVERLOAD_STANDBY_FORCE && DSTATE_LAST20->rload > OVERLOAD_STANDBY_FORCE)
			DD->flags &= ~FLAG_STANDBY_CHECKED;

		// set heaters back to auto when heating is indicated
		if (!DD->adj && DD->state == Standby && GSTATE_HEATING)
			DD->state = Auto;

		// force all heaters off and set to standby when heating is not indicated
		if (!DD->adj && DD->state == Auto && !GSTATE_HEATING) {
			DD->ramp_in = DD->total * -1;
			ramp_device(DD);
			DD->state = Standby;
		}
	}

	// akku is manually controlled
	if (AKKU->flags & FLAG_MANUAL)
		return;

	// update charge limit or set to AUTO
	if (AKKU_CHARGING && gstate->soc < 1000)
		AKKU->climit ? akku_charge(AKKU) : akku_auto(AKKU);

	// enable discharge if we have grid download
	if (gstate->soc > 100 && !AKKU_DISCHARGING && GSTATE_GRID_DLOAD)
		akku_discharge(AKKU);
}

static void emergency() {
	// not when locked or invalid - e.g. akku starts charging
	if (dstate->lock || PSTATE_INVALID)
		return;

	xlog("SOLAR dispatcher emergency shut down");

	// enable discharge no limit if all devices down and soc above 10%
	if (DSTATE_ALL_DOWN && gstate->soc > 100) {
		AKKU->dlimit = 0;
		akku_discharge(AKKU);
	}

	// shut down all devices
	for (device_t **dd = DEVICES; *dd; dd++) {
		DD->ramp_in = DD->total * -1;
		ramp_device(DD);
	}
}

// ramp up in POTD order
static void rampup() {
	device_t **dd = potd->devices;
	while (*dd && dstate->ramp >= RAMP) {
		DD->ramp_in = dstate->ramp;
		ramp_device(DD);
		dstate->ramp -= DD->ramp_out;
		xdebug("SOLAR ramp↑ %3d --> %3d --> %3d %s", DD->ramp_in, DD->ramp_out, dstate->ramp, DD->name);
//		if (DD->ramp_out)
//			msleep(111);
		dd++;
	}
}

// ramp down inverse POTD order
static void rampdown() {
	// jump to last entry
	device_t **dd = potd->devices;
	while (*dd)
		dd++;

	// now go backward - this gives reverse order
	while (dd-- != potd->devices && dstate->ramp < 0) {
		DD->ramp_in = dstate->ramp;
		ramp_device(DD);
		dstate->ramp -= DD->ramp_out;
		xdebug("SOLAR ramp↓ %3d <-- %3d <-- %3d %s", dstate->ramp, DD->ramp_out, DD->ramp_in, DD->name);
//		if (DD->ramp_out)
//			msleep(111);
	}
}

static void ramp() {
	// take over ramp power as ramp_in
	dstate->ramp_in = pstate->ramp;

	// take over ramp_in
	dstate->ramp = dstate->ramp_in;

	// rampdown
	if (dstate->ramp < 0)
		rampdown();

	// allow rampup after rampdown if power was released, but not when PV is going down
	if (dstate->ramp > 0 && !PSTATE_PVFALL)
		rampup();

	// take over ramp_out
	dstate->ramp_out = dstate->ramp;
}

static device_t* standby_exec(device_t *d) {
	int power = d->adj ? (d->power < 50 ? +500 : -500) : (d->power ? d->total * -1 : d->total);
	xlog("SOLAR executing standby check on %s with power=%d", d->name, power);
	d->flags |= FLAG_STANDBY_CHECK; // set check flag
	d->ramp_in = power;
	ramp_device(d);
	dstate->lock = WAIT_RESPONSE;
	return d;
}

static device_t* standby() {
	// try first powered adjustable device without RESPONSE flag
	for (device_t **dd = DEVICES; *dd; dd++)
		if (DD->state == Auto && DD->power && DD->adj && !DEV_STANDBY_CHECKED(DD) && !DEV_RESPONSE(DD))
			return standby_exec(DD);

	// try first powered adjustable device not yet checked
	for (device_t **dd = DEVICES; *dd; dd++)
		if (DD->state == Auto && DD->power && DD->adj && !DEV_STANDBY_CHECKED(DD))
			return standby_exec(DD);

	// try first powered device without RESPONSE flag
	for (device_t **dd = DEVICES; *dd; dd++)
		if (DD->state == Auto && DD->power && !DEV_STANDBY_CHECKED(DD) && !DEV_RESPONSE(DD))
			return standby_exec(DD);

	// try first powered device not yet checked
	for (device_t **dd = DEVICES; *dd; dd++)
		if (DD->state == Auto && DD->power && !DEV_STANDBY_CHECKED(DD))
			return standby_exec(DD);

	return 0;
}

static void steal() {
	// calculate steal power for each device
	for (device_t **dd = DEVICES; *dd; dd++) {

		// already calculated in solar-collector
		if (DD == AKKU)
			continue;

		// only when in AUTO mode and RESPONSE flag set and no OVERLOAD (we cannot be sure if the power is really consumed)
		DD->steal = 0;
		// if (DD->state == Auto && DEV_RESPONSE(DD) && dstate->rload < OVERLOAD_STEAL) {
		if (DD->state == Auto && dstate->rload < OVERLOAD_STEAL) {
			if (DD->adj && DD->min)
				// adjustable devices with minimum - all above minimum
				DD->steal = DD->load > DD->min ? DD->load - DD->min : 0;
			else
				// all
				DD->steal = DD->load;
			xdebug("SOLAR calculate steal %s=%d", DD->name, DD->steal);
		}
	}

	// collect steal power
	dstate->steal = 0; // reset
	for (device_t **dd = DEVICES; *dd; dd++)
		dstate->steal += DD->steal;

	// nothing to steal
	if (!dstate->steal)
		return;

	// check if we can steal from lower prioritized devices
	for (device_t **tt = potd->devices; *tt; tt++) {
		device_t *t = *tt; // thief

		// devices in AUTO or akku in CHARGE mode are allowed to steal
		int allowed = t->state == Auto || t->state == Charge;
		if (!allowed)
			continue;

		// thief already (full) on
		if (t->power == (t == AKKU ? 100 : t->adj ? 100 : 1))
			continue;

		// interlock device is powered up, thief must not be ramped up
		if (t->interlock && t->interlock->power)
			continue;

		// collect steal power from victims
		int loot = 0;
		for (device_t **vv = tt + 1; *vv; vv++)
			loot += (*vv)->steal;

		// nothing to steal
		if (!loot)
			continue;

		// positive ramp power can additionally be used
		loot += pstate->ramp > 0 ? pstate->ramp : 0;

		// calculate needed power to ramp up thief
		int need = t->total - t->load;
		if (t->min && !t->power)
			LOCUT(need, t->min)
		// akku or adjustable devices: all we can get
		if (t == AKKU || t->adj)
			HICUT(need, loot)
		// akku: maximal AC output of inverter 1
		if (t == AKKU)
			HICUT(need, pstate->ac1)
		LOCUT(need, 0)
		ZSHAPE(need, RAMP)
		xlog("SOLAR steal %16s loot=%d need=%d min=%d ac1=%d", t->name, loot, need, t->min, pstate->ac1);

		// no need or not enough to ramp up thief
		if (!need || need > loot)
			continue;

		// jump to last entry
		device_t **vv = potd->devices;
		while (*vv)
			vv++;

		// ramp down victims in inverse order till we have enough to ramp up thief
		loot = pstate->ramp > 0 ? pstate->ramp : 0;
		xlog("SOLAR %s   use ∑%4d <-- %4d ramp need=%d", t->name, loot, pstate->ramp, need);
		while (--vv != tt && loot < need) {
			device_t *v = *vv; // victim
			v->ramp_in = need < v->steal ? (need * -1) : (v->steal * -1);
			ramp_device(v);
			loot += v->ramp_out * -1;
			xlog("SOLAR %s steal ∑%4d <-- %4d <-- %4d from %s need=%d", t->name, loot, v->ramp_out, v->ramp_in, v->name, need);
		}

		// ramp up thief - no multi-ramp as boiler gets diff between total and min back!
		t->ramp_in = loot;
		ramp_device(t);

		// akku needs some time to reclaim power and to balance, avoid ramp up of freed energy
		dstate->lock = t == AKKU ? WAIT_RAMP * 3 : WAIT_RAMP;
		return;
	}
}

static void response(device_t *d) {
	if (!d->ramp_out)
		return;

	// check if we got a response on any phase - should be at least 2/3 of ramp_out
	int d1 = pstate->l1p - d->l1p;
	int d2 = pstate->l2p - d->l2p;
	int d3 = pstate->l3p - d->l3p;
	int delta = d->ramp_out - d->ramp_out / 3;
	int l1r = delta > 0 ? d1 > delta : d1 < delta;
	int l2r = delta > 0 ? d2 > delta : d2 < delta;
	int l3r = delta > 0 ? d3 > delta : d3 < delta;

	// is the device currently in standby check?
	int standby_check = DEV_STANDBY_CHECK(d);
	if (standby_check) {
		if (l1r || l2r || l3r) {
			xlog("SOLAR %s standby check negative, delta expected %d actual %d %d %d", d->name, delta, d1, d2, d3);
			d->flags |= FLAG_RESPONSE_OK;
			dstate->lock = WAIT_STANDBY; // avoid swing
		} else {
			xlog("SOLAR %s standby check positive, delta expected %d actual %d %d %d  --> entering standby", d->name, delta, d1, d2, d3);
			d->flags &= ~FLAG_RESPONSE_OK;
			d->power = -1; // force update
			d->ramp_in = d->total * -1;
			ramp_device(d);
			d->response = 0;
			d->state = Standby;
		}
		d->flags &= ~FLAG_STANDBY_CHECK; // remove check flag
		d->flags |= FLAG_STANDBY_CHECKED; // do not repeat the check
		return;
	}

	// flag with response OK and increment phase response counter
	if (l1r || l2r || l3r) {
		xlog("SOLAR %s response ok at %s%s%s, delta %d %d %d exp %d", d->name, l1r ? "L1" : "", l2r ? "L2" : "", l3r ? "L3" : "", d1, d2, d3, delta);
		d->flags |= FLAG_RESPONSE_OK;
		if (l1r)
			d->l1rc++;
		if (l2r)
			d->l2rc++;
		if (l3r)
			d->l3rc++;
		return;
	}

	// clear response flag
	xlog("SOLAR no response from %s", d->name);
	d->flags &= ~FLAG_RESPONSE_OK;
}

static void calculate_actions() {

	// clear action flags
	dstate->flags &= ~ACTION_FLAGS_MASK;

	// update akku
	AKKU->ts = now_ts;
	AKKU->load = pstate->akku * -1;
	AKKU->steal = pstate->steal * -1;
	AKKU->power = AKKU->total ? AKKU->load * 100 / AKKU->total : 0; // saturation -100%..0..100%
	AKKU->climit = params->akku_climit;
	AKKU->dlimit = params->akku_dlimit;

	// count down lock
	if (dstate->lock > 0)
		dstate->lock--;

	// no action
	if (dstate->lock || PSTATE_INVALID || PSTATE_BALANCE || PSTATE_EMERGENCY || !GSTATE_ONLINE || DSTATE_ALL_STANDBY)
		return;

	// ramp down
	if (pstate->ramp < 0 && !DSTATE_ALL_DOWN) {
		dstate->flags |= FLAG_ACTION_RAMP;
		return;
	}

	// permanent overload - force standby check without any restrictions
	int overload_force = dstate->rload > OVERLOAD_STANDBY_FORCE && DSTATE_LAST10->rload > OVERLOAD_STANDBY_FORCE && DSTATE_LAST20->rload > OVERLOAD_STANDBY_FORCE;
	if (overload_force && !DSTATE_ALL_DOWN && PSTATE_STABLE) {
		xlog("SOLAR overload_force rload=%d rload10=%d rload20=%d", dstate->rload, DSTATE_LAST10->rload, DSTATE_LAST20->rload);
		dstate->flags |= FLAG_ACTION_STANDBY;
		return;
	}

	// permanent overload - normal standby check when no grid download and no akku discharge
	int overload = dstate->rload > OVERLOAD_STANDBY && DSTATE_LAST10->rload > OVERLOAD_STANDBY && DSTATE_LAST20->rload > OVERLOAD_STANDBY;
	if (overload && !PSTATE_GRID_DLOAD && !PSTATE_AKKU_DCHARGE && !DSTATE_ALL_DOWN && PSTATE_STABLE) {
		xlog("SOLAR overload rload=%d rload10=%d rload20=%d", dstate->rload, DSTATE_LAST10->rload, DSTATE_LAST20->rload);
		dstate->flags |= FLAG_ACTION_STANDBY;
		return;
	}

	// steal logic twice per minute
	if (now->tm_sec == 15 || now->tm_sec == 45)
		if (!PSTATE_PVFALL && !GSTATE_PVFALL && !DSTATE_ALL_UP) {
			dstate->flags |= FLAG_ACTION_STEAL;
			return;
		}

	// ramp up
	if (pstate->ramp > 0 && !DSTATE_ALL_UP) {
		dstate->flags |= FLAG_ACTION_RAMP;
		return;
	}
}

static void calculate_dstate() {
	// clear state flags
	dstate->flags &= ~STATE_FLAGS_MASK;

	// clear values
	dstate->cload = dstate->rload = 0;

	// inverter status
	dstate->inv = inv1->state * 10 + inv2->state;

	// device loop (only when online)
	if (GSTATE_ONLINE) {

		dstate->flags |= FLAG_ALL_UP | FLAG_ALL_DOWN | FLAG_ALL_STANDBY;
		for (device_t **dd = DEVICES; *dd; dd++) {

			//  not for akku
			if (DD == AKKU)
				continue;

			// decrement response counter and check when expired
			if (DD->response)
				if (--DD->response == 0)
					response(DD);

			// check only devices in AUTO/MANUAL/STANDBY mode
			int check = DD->state == Auto || DD->state == Manual || DD->state == Standby;
			if (!check)
				continue;

			// calculated load (suppress minimum when in STANDBY)
			if (DD->state != Standby)
				dstate->cload += DD->load;

			// flags for all devices up/down/standby
			if (DD->power > 0)
				dstate->flags &= ~FLAG_ALL_DOWN;
			if (!DD->power || (DD->adj && DD->power != 100))
				dstate->flags &= ~FLAG_ALL_UP;
			if (DD->state != Standby)
				dstate->flags &= ~FLAG_ALL_STANDBY;
		}

		// add load (max baseload) when devices active
		if (!DSTATE_ALL_DOWN)
			dstate->cload += pstate->load < params->baseload ? pstate->load : params->baseload;

		// ratio between calculated load and actual load
		dstate->rload = pstate->load ? dstate->cload * 100 / pstate->load : 0;
	}

	// print dstate once per minute / on device action
	if (MINLY || DSTATE_ACTION)
		print_dstate();

	// copy to history
	memcpy(DSTATE_NOW, dstate, sizeof(dstate_t));
}

static void daily() {
	xdebug("SOLAR dispatcher executing daily tasks...");

	// dump phase response counter
	for (device_t **dd = DEVICES; *dd; dd++)
		xlog("SOLAR phase response counter l1=%02d l2=%02d l3=%02d %s", DD->l1rc, DD->l2rc, DD->l3rc, DD->name);
}

static void hourly() {
	xdebug("SOLAR dispatcher executing hourly tasks...");

	for (device_t **dd = DEVICES; *dd; dd++) {
		// clear flags
		DD->flags = 0;

		// set all back to AUTO mode
		if (DD->state == Manual || DD->state == Standby)
			DD->state = Auto;

		// set to INITIAL if not seen within last three hours
		unsigned int age = AGE(DD);
		if (age > 60 * 60 * 3)
			DD->state = Initial;
	}

	// set potd back to auto
	potd_manual = 0;
}

static void minly() {
	xdebug("SOLAR dispatcher executing minly tasks...");

	// update akku state
	akku_state(AKKU);

	// choose potd
	choose_program();

	// awake from standby or sleep
	if (now->tm_hour < 12) {
		int awake_lumi = sensor->lumi > 10;
		int awake_inv1 = pstate->mppt1v > MPPT_VOLTAGE_AWAKE || pstate->mppt2v > MPPT_VOLTAGE_AWAKE;
		int awake_inv2 = pstate->mppt3v > MPPT_VOLTAGE_AWAKE || pstate->mppt4v > MPPT_VOLTAGE_AWAKE;
		if (awake_lumi || awake_inv1 || awake_inv2)
			inverter_on();
	}

	// operation mode
	GSTATE_ONLINE ? online() : offline();
}

// toggle device power
void solar_toggle_name(const char *name) {
	device_t *d = get_by_name(name);
	toggle_device(d);
}

// toggle device power
void solar_toggle_id(unsigned int id, int relay) {
	device_t *d = get_by_id(id, relay);
	toggle_device(d);
}

// update device status from tasmota mqtt response
void solar_tasmota(tasmota_t *t) {
	for (int r = 0; r < RELAY_MAX; r++) {
		device_t *d = get_by_id(t->id, r);
		if (!d) {
			xdebug("SOLAR Warning! no device %06X relay %d configured!", t->id, r);
			continue;
		}

		d->ts = now_ts;

		if (d->state == Initial)
			d->state = Auto;

		if (d->adj) {
			d->power = t->gp8403_pc0;
			d->load = t->gp8403_pc0 * d->total / 100;
		} else {
			d->power = t->relay[r];
			d->load = t->relay[r] ? d->total : 0;
		}

		xlog("SOLAR update id=%06X name=%s relay=%d power=%d load=%d device=%s", t->id, t->name, r, d->power, d->load, d->name);
	}
}

// handle a subscribed mqtt message
void solar_dispatch(const char *topic, uint16_t tsize, const char *message, size_t msize) {

	// mosquitto_pub -h mqtt -t "solar/params/climit" -m 2500
	// TODO obsolete --> use modbus console
	if (!strncmp("solar/params/climit", topic, tsize)) {
		AKKU->climit = atoin(message, msize);
		akku_charge(AKKU);
		AKKU->flags |= FLAG_MANUAL;
	}

	// mosquitto_pub -h mqtt -t "solar/params/dlimit" -m 500
	// TODO obsolete --> use modbus console
	if (!strncmp("solar/params/dlimit", topic, tsize)) {
		AKKU->dlimit = atoin(message, msize);
		akku_discharge(AKKU);
		AKKU->flags |= FLAG_MANUAL;
	}

	// mosquitto_pub -h mqtt -t "solar/cmd/toggle" -m "{\"id\":\"B51597\", \"r\":\"3\"}"
	if (!strncmp("solar/cmd/toggle", topic, tsize)) {
		unsigned int id = 0, r = 0;
		json_scanf(message, msize, "{id:%x, r:%d}", &id, &r);
		solar_toggle_id(id, r);
	}

	// mosquitto_pub -h mqtt -t "solar/cmd/potd" -m "auto"
	if (!strncmp("solar/cmd/potd", topic, tsize)) {
		if (!strncmp("auto", message, msize)) {
			potd_manual = 0;
			choose_program();
		}
		if (!strncmp("infrar", message, msize))
			potd_manual = potd = (potd_t*) &INFRAR;
		if (!strncmp("boiler", message, msize))
			potd_manual = potd = (potd_t*) &BOILER;
		if (!strncmp("greedy", message, msize))
			potd_manual = potd = (potd_t*) &GREEDY;
		if (!strncmp("plenty", message, msize))
			potd_manual = potd = (potd_t*) &PLENTY;
		if (!strncmp("modest", message, msize))
			potd_manual = potd = (potd_t*) &MODEST;
	}

	// TODO weitere kommandos z.B.
	// "reset" --> alle devices zurück in AUTO mode setzen
	// "force_standby"
	// akku in standby oder auto setzen --> use modbus console
}

// handle console command
static void console(FILE *stream, char *line) {
	char *cmnd = strtok_r(line, SPACE, &line);
	char *arg1 = strtok_r(NULL, SPACE, &line);
	char *arg2 = strtok_r(NULL, SPACE, &line);
	xdebug("SOLAR console cmnd=%s arg1=%s arg2=%s", cmnd, arg1, arg2);

	switch (cmnd[0]) {
	case 'a':
		akku_auto(AKKU);
		AKKU->flags |= FLAG_MANUAL;
		break;
	case 'c':
		AKKU->climit = arg1 ? atoi(arg1) : 0;
		akku_charge(AKKU);
		AKKU->flags |= FLAG_MANUAL;
		break;
	case 'd':
		AKKU->dlimit = arg1 ? atoi(arg1) : 0;
		akku_discharge(AKKU);
		AKKU->flags |= FLAG_MANUAL;
		break;
	case 'o':
		int power = arg1 ? atoi(arg1) : 0;
		power ? inverter_on() : inverter_off();
		break;
	case 'r':
		for (device_t **dd = DEVICES; *dd; dd++) {
			DD->flags = 0;
			DD->state = Auto;
		}
		break;
	case 's':
		akku_standby(AKKU);
		AKKU->flags |= FLAG_MANUAL;
		break;
	default:
		fprintf(stream, "DISPATCHER unknown command %s\n", cmnd);
		fflush(stream);
	}
}

static void loop() {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL))
		return xlog("Error setting pthread_setcancelstate");

	// wait for tasmota discovery + sensor update
	sleep(1);

	// ask for initial power states
	for (device_t **dd = DEVICES; *dd; dd++) {
#ifdef TASMOTA
		if (DD->adj)
			tasmota_status_ask(DD->id, 10);
		else
			tasmota_power_ask(DD->id, DD->r);
#endif
	}

	// wait for power state responses
	sleep(1);

	// get initial akku state
	akku_state(AKKU);

	// initially select the program of the day
	choose_program();

	// suppress ramps directly after startup due to incomplete or wrong pstate
	dstate->lock = 10;

	// dispatcher main loop
	while (1) {

		// wait for collector
		sem_wait(&collector);

		// PROFILING_START

		// get actual time and store global
		now_ts = time(NULL);
		localtime_r(&now_ts, &now_tm);

		// calculate actions
		calculate_actions();

		if (PSTATE_EMERGENCY)
			emergency();

		if (DSTATE_ACTION_RAMP)
			ramp();

		if (DSTATE_ACTION_STANDBY)
			standby();

		if (DSTATE_ACTION_STEAL)
			steal();

		// calculate device state
		calculate_dstate();

		// MICROSECONDS("dispatcher")

		// cron jobs
		if (MINLY)
			minly();
		if (HOURLY)
			hourly();
		if (DAILY)
			daily();

		// web output
		json();

		// PROFILING_LOG("dispatcher")
	}
}

static int init() {
	// initialize global time structure
	now_ts = time(NULL);
	localtime_r(&now_ts, &now_tm);

	// create a socket for sending UDP messages
	sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (sock < 0)
		return xerr("SOLAR Error creating UDP socket");

	// initialize all devices with start values
	params->heating = 0;
	xlog("SOLAR initializing devices");
	for (device_t **dd = DEVICES; *dd; dd++) {
		if (DD->state == Disabled)
			continue;

		DD->ts = now_ts;
		DD->state = Initial;
		DD->l1rc = DD->l2rc = DD->l3rc = 0;

		// get IP address of boilers and disable when failed
		if (DD->adj) {
			DD->addr = resolve_ip(DD->name);
			if (DD->addr == 0)
				DD->state = Disabled;
		}

		// collect heating power
		if (!DD->adj)
			params->heating += DD->total;
	}

	// set interlock vice versa as both boilers hang on the same power line
	b1.interlock = &b2;
	b2.interlock = &b1;

	return 0;
}

static void stop() {
	if (sock)
		close(sock);
}

MCP_REGISTER(dispatcher, 12, &init, &stop, &loop, &console);
