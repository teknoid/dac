#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <math.h>

#include "solar-common.h"
#include "network.h"
#include "sunspec.h"
#include "utils.h"
#include "curl.h"
#include "mcp.h"

#define SUSPICIOUS_METER		50
#define MINIMUM_SOC				5

#define MAXCHARTE				(inverter1 && inverter1->nameplate ? SFI(inverter1->nameplate->MaxChaRte, inverter1->nameplate->MaxChaRte_SF) / 2 : 0)
#define MAXDISCHARTE			(inverter1 && inverter1->nameplate ? SFI(inverter1->nameplate->MaxDisChaRte, inverter1->nameplate->MaxDisChaRte_SF) / 2 : 0)
#define WHRTG					(inverter1 && inverter1->nameplate ? SFI(inverter1->nameplate->WHRtg, inverter1->nameplate->WHRtg_SF) : 0)

#define MINRSVPCT				(inverter1 && inverter1->storage ? SFI(inverter1->storage->MinRsvPct, inverter1->storage->MinRsvPct_SF) : 0)
#define STORCTL					(inverter1 && inverter1->storage ? inverter1->storage->StorCtl_Mod : 0)
#define INWRTE					(inverter1 && inverter1->storage ? inverter1->storage->InWRte : 0)
#define OUTWRTE					(inverter1 && inverter1->storage ? inverter1->storage->OutWRte : 0)

#define PX(x, y)				(x == 1 ? y.l1p : (x == 2 ? y.l2p : y.l3p))
#define SAMPLE(x)				x.l1p  = SFI(ss->meter->WphA, ss->meter->W_SF); x.l2p  = SFI(ss->meter->WphB, ss->meter->W_SF); x.l3p  = SFI(ss->meter->WphC, ss->meter->W_SF); x.grid  = SFI(ss->meter->W, ss->meter->W_SF);
#define SAMPLE_ADD(x)			x.l1p += SFI(ss->meter->WphA, ss->meter->W_SF); x.l2p += SFI(ss->meter->WphB, ss->meter->W_SF); x.l3p += SFI(ss->meter->WphC, ss->meter->W_SF); x.grid += SFI(ss->meter->W, ss->meter->W_SF);
#define SUBTRACT(x, y)			x.l1p -= y.l1p; x.l2p -= y.l2p; x.l3p -= y.l3p; x.grid -= y.grid;
#define PRINTI(i, x)			printf("%5d %4d W  %4d W  %4d W | %4d W\n", i, x.l1p, x.l2p, x.l3p, x.grid);
#define PRINTS(s, x)			printf("%s %4d W  %4d W  %4d W | %4d W\n", s, x.l1p, x.l2p, x.l3p, x.grid);

// sunspec devices
static sunspec_t *inverter1 = 0, *inverter2 = 0, *meter = 0;

static int control = 1;

//#ifdef SOLAR_MAIN
//// provide global symbols for solar-common.h when not linked to collector / dispatcher
//counter_t cc, *counter = &cc;
//gstate_t gs, *gstate = &gs;
//pstate_t ps, *pstate = &ps;
//params_t pa, *params = &pa;
//device_t i1 = { .name = "fronius10" }, *inv1 = &i1;
//device_t i2 = { .name = "fronius7" }, *inv2 = &i2;
//#endif

void read_trigger() {
	sem_post(&inverter1->start);
	sem_post(&inverter2->start);
	sem_post(&meter->start);
}

void read_wait() {
	sem_wait(&inverter1->finish);
	// do not wait for Fronius7 as he goes into sleep mode overnight
	// sem_wait(&inverter2->finish);
	sem_wait(&meter->finish);
}

int inverter_on() {
	return sunspec_controls_conn(inverter1, 1);
}

int inverter_off() {
	return sunspec_controls_conn(inverter1, 0);
}

int akku_auto(device_t *akku) {
	return sunspec_storage_auto(inverter1);
}

int akku_standby(device_t *akku) {
	return sunspec_storage_standby(inverter1);
}

int akku_charge(device_t *akku) {
	return sunspec_storage_charge(inverter1, akku->climit);
}

int akku_discharge(device_t *akku) {
	return sunspec_storage_discharge(inverter1, akku->dlimit);
}

void akku_state(device_t *akku) {
	int ilimit = sunspec_storage_get_ilimit();
	int olimit = sunspec_storage_get_olimit();

	HICUT(ilimit, params->akku_cmax)
	HICUT(olimit, params->akku_dmax)

	if (!ilimit)
		ilimit = params->akku_cmax;
	if (!olimit)
		olimit = params->akku_dmax;

	olimit *= -1;

	switch (STORCTL) {
	case (FLAG_LIMIT_CHARGE | FLAG_LIMIT_DISCHARGE):
		if (INWRTE == 0 && OUTWRTE == 0) {
			akku->state = Standby;
			akku->total = 0;
		} else if (INWRTE == 0) {
			akku->state = Discharge;
			akku->total = olimit;
		} else if (OUTWRTE == 0) {
			akku->state = Charge;
			akku->total = ilimit;
		} else {
			akku->state = Auto;
			akku->total = pstate->akku > 0 ? olimit : ilimit;
		}
		break;

	case FLAG_LIMIT_CHARGE:
		if (INWRTE == 0) {
			akku->state = Discharge;
			akku->total = olimit;
		} else {
			akku->state = Charge;
			akku->total = ilimit;
		}
		break;

	case FLAG_LIMIT_DISCHARGE:
		if (OUTWRTE == 0) {
			akku->state = Charge;
			akku->total = ilimit;
		} else {
			akku->state = Discharge;
			akku->total = olimit;
		}
		break;

	default:
		akku->state = Auto;
		akku->total = pstate->akku > 0 ? olimit : ilimit;
	}

	// xlog("SOLAR akku storctl=%d inwrte=%d outwrte=%d state=%d total=%d", STORCTL, INWRTE, OUTWRTE, akku->state, akku->total);
}

// inverter1 is Fronius Symo GEN24 10.0 with connected BYD Akku
static void update_inverter1(sunspec_t *ss) {
	if (!ss->inverter) {
		inv1->state = pstate->ac1 = pstate->dc1 = pstate->mppt1p = pstate->mppt2p = pstate->akku = 0;
		return;
	}

	inv1->state = ss->inverter->St;
	ss->sleep = 0;

	// mppt voltage is always available
	pstate->mppt1v = SFI(ss->mppt->m1_DCV, ss->mppt->DCV_SF);
	pstate->mppt2v = SFI(ss->mppt->m2_DCV, ss->mppt->DCV_SF);

	switch (ss->inverter->St) {
	case I_STATUS_OFF:
		pstate->ac1 = pstate->dc1 = pstate->mppt1p = pstate->mppt2p = pstate->akku = 0;
		break;

	case I_STATUS_STANDBY:
	case I_STATUS_SLEEPING:
		pstate->ac1 = pstate->dc1 = pstate->mppt1p = pstate->mppt2p = pstate->akku = 0;
		ss->sleep = time(NULL) + SLEEP_TIME_SLEEPING; // let the inverter sleep
		break;

	case I_STATUS_STARTING:
		pstate->ac1 = pstate->dc1 = pstate->mppt1p = pstate->mppt2p = pstate->akku = 0;
		ss->sleep = time(NULL) + SLEEP_TIME_STARTING;
		break;

	case I_STATUS_MPPT:
		pstate->ac1 = SFI(ss->inverter->W, ss->inverter->W_SF);
		pstate->dc1 = SFI(ss->inverter->DCW, ss->inverter->DCW_SF);

		pstate->mppt1p = SFI(ss->mppt->m1_DCW, ss->mppt->DCW_SF);
		pstate->mppt2p = SFI(ss->mppt->m2_DCW, ss->mppt->DCW_SF);

		counter->mppt1 = SFUI(ss->mppt->m1_DCWH, ss->mppt->DCWH_SF);
		counter->mppt2 = SFUI(ss->mppt->m2_DCWH, ss->mppt->DCWH_SF);

		int mppt3 = SFI(ss->mppt->m3_DCW, ss->mppt->DCW_SF);
		int mppt4 = SFI(ss->mppt->m4_DCW, ss->mppt->DCW_SF);
		int iakku = mppt3 > 0 ? mppt3 * -1 : mppt4;
		// int cakku = pstate->dc1 - pstate->mppt1p - pstate->mppt2p; // akku power self calculated: DC minus PV
		pstate->akku = iakku;
		gstate->soc = SFF(ss->storage->ChaState, ss->storage->ChaState_SF) * 10; // store x10 scaled
		// xlog("SOLAR %s m3_DCW=%d m4_DCW=%d iakku=%d cakku=%d", ss->name, mppt3, mppt4, iakku, cakku);

		// pstate->f = ss->inverter->Hz - 5000; // store only the diff
		// pstate->l1v = SFI(ss->inverter->PhVphA, ss->inverter->V_SF);
		// pstate->l2v = SFI(ss->inverter->PhVphB, ss->inverter->V_SF);
		// pstate->l3v = SFI(ss->inverter->PhVphC, ss->inverter->V_SF);
		break;

	case I_STATUS_FAULT:
		uint16_t active_state_code = 0;
		sunspec_read_reg(ss, 214, &active_state_code);
		xlog("SOLAR %s inverter St=%d Evt1=%d Evt2=%d F_Active_State_Code=%d", ss->name, ss->inverter->St, ss->inverter->Evt1, ss->inverter->Evt2, active_state_code);
		// cross check - this is normal when no pv is produced
		if (pstate->mppt3p < NOISE10)
			ss->sleep = time(NULL) + SLEEP_TIME_SLEEPING;
		break;

	default:
		xlog("SOLAR %s inverter St=%d W=%d DCW=%d ", ss->name, ss->inverter->St, ss->inverter->W, ss->inverter->DCW);
		pstate->ac1 = pstate->dc1 = pstate->mppt1p = pstate->mppt2p = pstate->mppt1v = pstate->mppt2v = pstate->akku = 0;
	}
}

// inverter2 is Fronius Symo 7.0-3-M
static void update_inverter2(sunspec_t *ss) {
	if (!ss->inverter) {
		inv2->state = pstate->ac2 = pstate->dc2 = pstate->mppt3p = pstate->mppt4p = 0;
		return;
	}

	inv2->state = ss->inverter->St;
	ss->sleep = 0;

	// mppt voltage is always available
	pstate->mppt3v = SFI(ss->mppt->m1_DCV, ss->mppt->DCV_SF);
	pstate->mppt4v = SFI(ss->mppt->m2_DCV, ss->mppt->DCV_SF);

	switch (ss->inverter->St) {
	case I_STATUS_OFF:
		pstate->ac2 = pstate->dc2 = pstate->mppt3p = pstate->mppt4p = 0;
		break;

	case I_STATUS_STANDBY:
	case I_STATUS_SLEEPING:
		pstate->ac2 = pstate->dc2 = pstate->mppt3p = pstate->mppt4p = 0;
		ss->sleep = time(NULL) + SLEEP_TIME_SLEEPING; // let the inverter sleep
		break;

	case I_STATUS_STARTING:
		pstate->ac2 = pstate->dc2 = pstate->mppt3p = pstate->mppt4p = 0;
		ss->sleep = time(NULL) + SLEEP_TIME_STARTING;
		break;

	case I_STATUS_MPPT:
		pstate->ac2 = SFI(ss->inverter->W, ss->inverter->W_SF);
		pstate->dc2 = SFI(ss->inverter->DCW, ss->inverter->DCW_SF);

		pstate->mppt3p = SFI(ss->mppt->m1_DCW, ss->mppt->DCW_SF);
		pstate->mppt4p = SFI(ss->mppt->m2_DCW, ss->mppt->DCW_SF);

		counter->mppt3 = SFUI(ss->mppt->m1_DCWH, ss->mppt->DCWH_SF);
		counter->mppt4 = SFUI(ss->mppt->m2_DCWH, ss->mppt->DCWH_SF);

		break;

	case I_STATUS_FAULT:
		// uint16_t active_state_code = 0;
		// sunspec_read_reg(ss, 214, &active_state_code);
		// xdebug("SOLAR %s inverter St=%d Evt1=%d Evt2=%d F_Active_State_Code=%d", ss->name, ss->inverter->St, ss->inverter->Evt1, ss->inverter->Evt2, active_state_code);
		// cross check - this is normal when no pv is produced
		if (pstate->mppt1p < NOISE10)
			ss->sleep = time(NULL) + SLEEP_TIME_SLEEPING;
		break;

	default:
		xlog("SOLAR %s inverter St=%d W=%d DCW=%d ", ss->name, ss->inverter->St, ss->inverter->W, ss->inverter->DCW);
		pstate->ac2 = pstate->dc2 = pstate->mppt3p = pstate->mppt4p = pstate->mppt3v = pstate->mppt4v = 0;
	}

	// fix disconnected MPPT4
	pstate->mppt4p = pstate->mppt4v = 0;
}

// meter is Fronius Smart Meter TS 65A-3
static void update_meter(sunspec_t *ss) {
	if (!ss->meter)
		return;

	pstate->l1p = SFI(ss->meter->WphA, ss->meter->W_SF);
	pstate->l2p = SFI(ss->meter->WphB, ss->meter->W_SF);
	pstate->l3p = SFI(ss->meter->WphC, ss->meter->W_SF);
	pstate->l1v = ss->meter->PhVphA; // keep decimals
	pstate->l2v = ss->meter->PhVphB; // keep decimals
	pstate->l3v = ss->meter->PhVphC; // keep decimals
	pstate->f = ss->meter->Hz - 5000; // store difference

	counter->consumed = SFUI(ss->meter->TotWhImp, ss->meter->TotWh_SF);
	counter->produced = SFUI(ss->meter->TotWhExp, ss->meter->TotWh_SF);

	// validate grid meter and self calculated
	int gmeter = SFI(ss->meter->W, ss->meter->W_SF);
	int gcalc = pstate->l1p + pstate->l2p + pstate->l3p;
	int diff = gmeter - gcalc;
	if (diff < -SUSPICIOUS_METER || diff > SUSPICIOUS_METER)
		xlog("SOLAR suspicious meter values detected p1=%d p2=%d p3=%d sum=%d grid=%d diff=%d ", pstate->l1p, pstate->l2p, pstate->l3p, gcalc, gmeter, diff);

	// don't use meter grid, use self calculated
	pstate->grid = gcalc;
}

static void drive(int sock, struct sockaddr *sa, sunspec_t *ss, pstate_t measure[], pstate_t offset, int v, int i) {
	char message[16];

	snprintf(message, 16, "v:%d:%d", v, 0);
	sendto(sock, message, strlen(message), 0, sa, sizeof(*sa));
	msleep(3000);
	sunspec_meter_read(ss);
	SAMPLE(measure[i])
	SUBTRACT(measure[i], offset)
	PRINTI(v, measure[i])
}

static void drive010mv(int sock, struct sockaddr *sa, sunspec_t *ss, pstate_t measure[], pstate_t offset, int vstart) {
	for (int i = 0; i < 100; i++) {
		int voltage = vstart + i * 10;
		int idx = vstart / 10 + i;
		drive(sock, sa, ss, measure, offset, voltage, idx);
	}
}

static void drive050mv(int sock, struct sockaddr *sa, sunspec_t *ss, pstate_t measure[], pstate_t offset, int vstart) {
	for (int i = 0; i < 20; i++) {
		int voltage = vstart + i * 50;
		int idx = vstart / 10 + i * 5;
		drive(sock, sa, ss, measure, offset, voltage, idx);
	}
}

static void drive100mv(int sock, struct sockaddr *sa, sunspec_t *ss, pstate_t measure[], pstate_t offset, int vstart) {
	for (int i = 0; i < 10; i++) {
		int voltage = vstart + i * 100;
		int idx = vstart / 10 + i * 10;
		drive(sock, sa, ss, measure, offset, voltage, idx);
	}
}

// Kalibrierung über SmartMeter mit Laptop im Akku-Betrieb:
// - Nur Nachts
// - Akku aus
// - Külschränke aus
// - Heizung aus
// - Rechner aus
static int calibrate(char *name) {
	const char *addr = resolve_ip(name);
	char message[16], filename[32];
	pstate_t offset_start, offset_end, measure[1000];
	sunspec_t *ss = sunspec_init("meter", "fronius10", 200);

	// create a socket
	int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (sock < 0)
		return xerr("SOLAR Error creating UDP socket");

	// write IP and port into sockaddr structure
	struct sockaddr_in sock_addr_in = { 0 };
	sock_addr_in.sin_family = AF_INET;
	sock_addr_in.sin_port = htons(1975);
	sock_addr_in.sin_addr.s_addr = inet_addr(addr);
	struct sockaddr *sa = (struct sockaddr*) &sock_addr_in;

	printf("starting calibration on %s (%s)\n", name, addr);
	snprintf(message, 16, "v:0:0");
	sendto(sock, message, strlen(message), 0, sa, sizeof(*sa));
	sleep(5);

	// average offset power at start
	printf("calculating offset start\n");
	ZERO(offset_start);
	for (int i = 0; i < 10; i++) {
		sunspec_meter_read(ss);
		SAMPLE_ADD(offset_start)
		PRINTI(i, offset_start)
		sleep(1);
	}
	offset_start.grid = offset_start.grid / 10 + (offset_start.grid % 10 < 5 ? 0 : 1);
	offset_start.l1p = offset_start.l1p / 10 + (offset_start.l1p % 10 < 5 ? 0 : 1);
	offset_start.l2p = offset_start.l2p / 10 + (offset_start.l2p % 10 < 5 ? 0 : 1);
	offset_start.l3p = offset_start.l3p / 10 + (offset_start.l3p % 10 < 5 ? 0 : 1);
	PRINTS("average offset_start --> ", offset_start);
	sleep(5);

	// do a full drive over SSR characteristic load curve from cold to hot and capture power
	printf("starting measurement\n");
	ZERO(measure);
	drive010mv(sock, sa, ss, measure, offset_start, 2000);
	drive050mv(sock, sa, ss, measure, offset_start, 3000);
	drive050mv(sock, sa, ss, measure, offset_start, 4000);
	drive100mv(sock, sa, ss, measure, offset_start, 5000);
	drive100mv(sock, sa, ss, measure, offset_start, 6000);
	drive100mv(sock, sa, ss, measure, offset_start, 7000);

	// switch off
	snprintf(message, 16, "v:0:0");
	sendto(sock, message, strlen(message), 0, sa, sizeof(*sa));
	sleep(5);

	// average offset power at end
	printf("calculating offset end\n");
	ZERO(offset_end);
	for (int i = 0; i < 10; i++) {
		sunspec_meter_read(ss);
		SAMPLE_ADD(offset_end)
		PRINTI(i, offset_end)
		sleep(1);
	}
	offset_end.grid = offset_end.grid / 10 + (offset_end.grid % 10 < 5 ? 0 : 1);
	offset_end.l1p = offset_end.l1p / 10 + (offset_end.l1p % 10 < 5 ? 0 : 1);
	offset_end.l2p = offset_end.l2p / 10 + (offset_end.l2p % 10 < 5 ? 0 : 1);
	offset_end.l3p = offset_end.l3p / 10 + (offset_end.l3p % 10 < 5 ? 0 : 1);
	PRINTS("average offset_start --> ", offset_start);
	PRINTS("average offset_end   --> ", offset_end);

	// write
	snprintf(filename, 32, "/tmp/%s.csv", name);
	store_table_csv(measure, PSTATE_SIZE, 1000, PSTATE_HEADER, filename);
	snprintf(filename, 32, "/tmp/%s.bin", name);
	store_blob(filename, measure, sizeof(measure));

	// cleanup
	close(sock);
	sunspec_stop(ss);
	return 0;
}

static int evaluate(char *name, int argc, char **argv) {
	pstate_t measure[1000];
	char filename[32];

	int c, pmax = 2000;
	while ((c = getopt(argc, argv, "x:")) != -1) {
		switch (c) {
		case 'x':
			pmax = atoi(optarg);
			break;
		default:
			xlog("unknown getopt %c", c);
		}
	}
	int onepercent = pmax / 100;

	// read
	snprintf(filename, 32, "/tmp/%s.bin", name);
	load_blob(filename, measure, sizeof(measure));

	// find phase
	pstate_t sum;
	ZERO(sum);
	for (int i = 1; i < 1000; i++)
		iadd(&sum, &measure[i], PSTATE_SIZE);
	int phase = 0;
	if (sum.l1p > sum.l2p && sum.l1p > sum.l3p)
		phase = 1;
	if (sum.l2p > sum.l1p && sum.l2p > sum.l3p)
		phase = 2;
	if (sum.l3p > sum.l1p && sum.l3p > sum.l2p)
		phase = 3;
	if (!phase) {
		printf("unable to detect phase\n");
		return 0;
	}

	printf("detected phase %d\n", phase);

	// build raster table
	int raster[101];
	ZERO(raster);
	raster[0] = 0;
	raster[100] = 10000;
	for (int i = 1; i < 100; i++) {

		// calculate next target power
		int target = onepercent * i;

		// find closest power to target power
		int dmin = pmax;
		for (int j = 0; j < 1000; j++) {
			int p = phase == 1 ? measure[j].l1p : phase == 2 ? measure[j].l2p : measure[j].l3p;
			int delta = target > p ? (target - p) : (p - target);
			if (delta < dmin) {
				dmin = delta;
				raster[i] = j;
			}
		}

		// index corresponds to mV giving desired power
		int idx = raster[i];
		int p = phase == 1 ? measure[idx].l1p : phase == 2 ? measure[idx].l2p : measure[idx].l3p;
		int delta = p - target;
		int mv = idx * 10 - delta;
		int mv5 = ROUND5(mv);
		raster[i] = mv5;
		int dmv = raster[i] - raster[i - 1];
		printf("target=%4d measure=%4dW delta=%3d --> idx=%3d %4dmV delta=%d\n", target, p, delta, idx, mv5, dmv);
	}

	// dump raster table
	printf("\nphase angle voltage table 0..100%% --> 0..%dW in %dW steps:\n\n", pmax, onepercent);
	printf("    %d, ", raster[0]);
	for (int i = 1; i <= 100; i++) {
		printf("%d", raster[i]);
		if (i != 100 && i % 10 == 0)
			printf(",\n       ");
		else if (i != 100)
			printf(", ");
	}
	printf("\n\n");

	return 0;
}

static int validate(char *name, int argc, char **argv) {
	pstate_t measure[101];
	char message[16];

	int c, pmax = 2000;
	while ((c = getopt(argc, argv, "x:")) != -1) {
		switch (c) {
		case 'x':
			pmax = atoi(optarg);
			break;
		default:
			xlog("unknown getopt %c", c);
		}
	}

	const char *addr = resolve_ip(name);
	sunspec_t *ss = sunspec_init("meter", "fronius10", 200);

	// create a socket
	int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (sock < 0)
		return xerr("SOLAR Error creating UDP socket");

	// write IP and port into sockaddr structure
	struct sockaddr_in sock_addr_in = { 0 };
	sock_addr_in.sin_family = AF_INET;
	sock_addr_in.sin_port = htons(1975);
	sock_addr_in.sin_addr.s_addr = inet_addr(addr);
	struct sockaddr *sa = (struct sockaddr*) &sock_addr_in;

	snprintf(message, 16, "p:%d:%d", 0, 0);
	sendto(sock, message, strlen(message), 0, sa, sizeof(*sa));
	sleep(5);
	printf("starting validation on %s (%s)\n", name, addr);

	for (int i = 0; i <= 100; i++) {
		snprintf(message, 16, "p:%d:%d", i, 0);
		sendto(sock, message, strlen(message), 0, sa, sizeof(*sa));
		if (i < 10)
			msleep(5000);
		else if (i < 20)
			msleep(4000);
		else if (i < 30)
			msleep(3000);
		else if (i < 40)
			msleep(2000);
		else
			msleep(1000);
		sunspec_meter_read(ss);
		SAMPLE(measure[i])
		if (i > 0) {
			SUBTRACT(measure[i], measure[0])
		}
		PRINTI(i, measure[i])
	}

	// find phase
	pstate_t sum;
	ZERO(sum);
	for (int i = 0; i < 100; i++)
		iadd(&sum, &measure[i], PSTATE_SIZE);
	int phase = 0;
	if (sum.l1p > sum.l2p && sum.l1p > sum.l3p)
		phase = 1;
	if (sum.l2p > sum.l1p && sum.l2p > sum.l3p)
		phase = 2;
	if (sum.l3p > sum.l1p && sum.l3p > sum.l2p)
		phase = 3;
	if (!phase) {
		printf("unable to detect phase\n");
		return 0;
	}

	printf("detected phase %d\n", phase);

	for (int i = 1; i <= 100; i++) {
		int px = i * pmax / 100;
		int py = phase == 1 ? measure[i].l1p : phase == 2 ? measure[i].l2p : measure[i].l3p;
		int pd = py - px;
		int pe = py * 100 / px;
		printf("i=%3d expected=%4d power=%4d diff=%3d error=%.2f\n", i, px, py, pd, FLOAT100(pe));
	}

	snprintf(message, 16, "p:%d:%d", 0, 0);
	sendto(sock, message, strlen(message), 0, sa, sizeof(*sa));

	return 0;
}

// -X: limit charge, +X: limit discharge
static int storage_limit(char *arg) {
	sunspec_t *ss = sunspec_init("fronius10", "fronius10", 1);

	int rc = 0;
	int wh = atoi(arg);
	if (wh > 0)
		rc = sunspec_storage_discharge(ss, wh);
	if (wh < 0)
		rc = sunspec_storage_charge(ss, wh * -1);
	sunspec_stop(ss);
	return rc;
}

// set minimum SoC
static int storage_min(char *arg) {
	sunspec_t *ss = sunspec_init("fronius10", "fronius10", 1);
	int rc = sunspec_storage_minimum_soc(ss, atoi(arg));
	sunspec_stop(ss);
	return rc;
}

// set storage into standby mode
static int storage_auto(char *arg) {
	sunspec_t *ss = sunspec_init("fronius10", "fronius10", 1);
	int rc = sunspec_storage_auto(ss);
	sunspec_stop(ss);
	return rc;
}

// set storage into auto mode
static int storage_standby(char *arg) {
	sunspec_t *ss = sunspec_init("fronius10", "fronius10", 1);
	int rc = sunspec_storage_standby(ss);
	sunspec_stop(ss);
	return rc;
}

// switch inverter on or off
static int inverter_on_off(char *arg) {
	sunspec_t *ss = sunspec_init("fronius10", "fronius10", 1);
	int rc = sunspec_controls_conn(ss, atoi(arg));
	sunspec_stop(ss);
	return rc;
}

// sample grid values from meter
static int grid() {
	pstate_t pp, *p = &pp;
	sunspec_t *ss = sunspec_init("meter", "fronius10", 200);

	while (1) {
		msleep(666);
		sunspec_meter_read(ss);

		p->grid = SFI(ss->meter->W, ss->meter->W_SF);
		p->l1p = SFI(ss->meter->WphA, ss->meter->W_SF);
		p->l2p = SFI(ss->meter->WphB, ss->meter->W_SF);
		p->l3p = SFI(ss->meter->WphC, ss->meter->W_SF);
		p->l1v = SFI(ss->meter->PhVphA, ss->meter->V_SF);
		p->l2v = SFI(ss->meter->PhVphB, ss->meter->V_SF);
		p->l3v = SFI(ss->meter->PhVphC, ss->meter->V_SF);
		p->f = ss->meter->Hz; // without scaling factor

		printf("%5d W  |  %4d W  %4d W  %4d W  |  %d V  %d V  %d V  |  %5.2f Hz\n", p->grid, p->l1p, p->l2p, p->l3p, p->l1v, p->l2v, p->l3v, FLOAT100(p->f));
	}

	sunspec_stop(ss);
	return 0;
}

// measure time between load change and meter response
static int latency() {
	pstate_t x, y;
	sunspec_t *ss = sunspec_init("meter", "fronius10", 200);

	// use curl instead of mqtt for switching on and off (no additional latency)

	// switch on
	int count = 0;
	sunspec_meter_read(ss);
	SAMPLE(x)
	PRINTI(count, x)
	curl_oneshot("http://infrared/cm?cmnd=Power3%20On");
	while (1) {
		sunspec_meter_read(ss);
		SAMPLE(y)
		PRINTI(count, y)
		int dl1p = abs(x.l1p - y.l1p);
		int dl2p = abs(x.l2p - y.l2p);
		int dl3p = abs(x.l3p - y.l3p);
		int dgrid = abs(x.grid - y.grid);
		if (dl1p > 100 || dl2p > 100 || dl3p > 100 || dgrid > 50)
			break;
		count++;
		msleep(200);
	}
	printf("detected ON meter response after %dms\n", count * 200);

	// switch off
	sleep(5);
	count = 0;
	sunspec_meter_read(ss);
	SAMPLE(x)
	PRINTI(count, x)
	curl_oneshot("http://infrared/cm?cmnd=Power3%20Off");
	while (1) {
		sunspec_meter_read(ss);
		SAMPLE(y)
		PRINTI(count, y)
		int dl1p = abs(x.l1p - y.l1p);
		int dl2p = abs(x.l2p - y.l2p);
		int dl3p = abs(x.l3p - y.l3p);
		if (dl1p > 100 || dl2p > 100 || dl3p > 100)
			break;
		count++;
		msleep(200);
	}
	printf("detected OFF meter response after %dms\n", count * 200);

	sunspec_stop(ss);
	return 0;
}

static void console(FILE *stream, char *line) {
	char *rest = line;
	char *cmnd = strtok_r(rest, " ", &rest);
	char *arg1 = strtok_r(rest, " ", &rest);
	// char *arg2 = strtok_r(rest, " ", &rest);
	// xdebug("SOLAR console cmnd=%s arg1=%s arg2=%s", cmnd, arg1, arg2);

	switch (cmnd[0]) {
	case 'a':
		return (void) sunspec_storage_auto(inverter1);
	case 'c':
		return (void) sunspec_storage_charge(inverter1, atoi(arg1));
	case 'd':
		return (void) sunspec_storage_discharge(inverter1, atoi(arg1));
	case 'o':
		return (void) sunspec_controls_conn(inverter1, atoi(arg1));
	case 's':
		return (void) sunspec_storage_standby(inverter1);
	default:
		fprintf(stream, "unknown command %s\n", cmnd);
		fflush(stream);
	}
}

static int init() {
	inverter1 = sunspec_init_poll("fronius10", "fronius10", 1, &update_inverter1);
	inverter2 = sunspec_init_poll("fronius7", "fronius7", 2, &update_inverter2);
	meter = sunspec_init_poll("meter", "fronius10", 200, &update_meter);

	// stop if Fronius10 is not available
	if (!inverter1)
		return xerr("SOLAR modbus no connection to inverter1");

	// use the same lock as both run against same IP address
	// meter does not work on odroid then
//	meter->lock = inverter1->lock;

	// allow storage control
	inverter1->control = control;

	// do not continue before we have SoC value from Fronius10
	int retry = 100;
	while (--retry) {
		msleep(100);
		if (inverter1->storage != 0 && inverter1->storage->ChaState != 0)
			break;
	}
	if (!retry)
		return xerr("SOLAR modbus no SoC from %s", inverter1->name);

	// minimum SoC: 5%
	sunspec_storage_minimum_soc(inverter1, MINIMUM_SOC);

	params->akku_capacity = WHRTG;
	params->akku_minsoc = MINRSVPCT;
	params->akku_cmax = MAXCHARTE;
	params->akku_dmax = MAXDISCHARTE;
#define MODBUS_TEMPLATE "SOLAR modbus %s ready retry=%d storage capacity=%d cmax=%d dmax=%d msoc=%d"
	xlog(MODBUS_TEMPLATE, inverter1->name, retry, params->akku_capacity, params->akku_cmax, params->akku_dmax, params->akku_minsoc);

	return 0;
}

static void stop() {
	sunspec_stop(meter);
	sunspec_stop(inverter2);
	sunspec_stop(inverter1);
}

static int test() {
	return 0;
}

int solar_main(int argc, char **argv) {
	int c;
	while ((c = getopt(argc, argv, "ac:e:gi:lmo:stv:y")) != -1) {
		// printf("getopt %c\n", c);
		switch (c) {
		case 'a':
			return storage_auto(optarg);
		case 'c':
			// ./solar -c boiler1
			return calibrate(optarg);
		case 'e':
			// ./solar -e boiler1 -x 2000
			return evaluate(optarg, argc, argv);
		case 'g':
			return grid();
		case 'i':
			return storage_limit(optarg);
		case 'l':
			control = 0; // disable storage control in loop mode
			return mcp_main(argc, argv);
		case 'm':
			return storage_min(optarg);
		case 'o':
			return inverter_on_off(optarg);
		case 's':
			return storage_standby(optarg);
		case 't':
			return test();
		case 'v':
			// ./solar -v boiler1 -x 2000
			return validate(optarg, argc, argv);
		case 'y':
			return latency();
		default:
			xlog("unknown getopt %c", c);
		}
	}

	return 0;
}

#ifdef SOLAR_MAIN
int main(int argc, char **argv) {
	return solar_main(argc, argv);
}
#endif

MCP_REGISTER(modbus, 10, &init, &stop, NULL, &console);
