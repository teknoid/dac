// gcc -Wall -DMCP -DSTDOUT -DDEBUG -I./include -o devinput devinput.c utils.c network.c mcp.c

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>

#include <linux/input.h>
#include <linux/input-event-codes.h>

// Makefile: make keytable
#include <keytable.h>

#include "utils.h"
#include "mpd.h"
#include "mcp.h"

#ifndef DEVINPUT_MO
#define DEVINPUT_MO				"/dev/input/event3"
#endif

#ifndef DEVINPUT_IR
#define DEVINPUT_IR				"/dev/input/infrared"
#endif

#ifndef DEVINPUT_RA
#define DEVINPUT_RA				"/dev/input/rotary_axis"
#endif

#ifndef DEVINPUT_RB
#define DEVINPUT_RB				"/dev/input/rotary_button"
#endif

typedef struct _devinput devinput_t;

typedef void (*reader_t)(devinput_t *di);

struct _devinput {
	const char *device;
	char name[BUF32];
	int fd;
	unsigned int key;
	struct input_event event;
	pthread_t thread;
};

static devinput_t *mo = NULL, *ir = NULL, *ra = NULL, *rb = NULL;

// TODO devinput_register mit der sich mpd und dac handler registrieren können

static char* get_name(unsigned int key) {
	struct parse_event *p;

	for (p = key_events; p->name; p++)
		if (key == p->value)
			return p->name;

	return NULL;
}

static int get_key(const char *name) {
	struct parse_event *p;

	for (p = key_events; p->name; p++)
		if (!strcmp(name, p->name))
			return p->value;

	return 0;
}

static void devinput_handle(devinput_t *di) {
	xdebug("DEVINPUT %s handle key press event %s (%d)", di->name, get_name(di->key), di->key);

#ifdef MPD
	mpd_handle(di->key);
#endif
}

static void devinput_read(devinput_t *di) {
	int nread = read(di->fd, &di->event, sizeof(struct input_event));

	if (nread == 0)
		pthread_exit(NULL); // EOF

	if (nread == -1) {
		if (errno != EINTR)
			xlog("DEVINPUT %s error %s", di->name, strerror(errno));
		pthread_exit(NULL);
	}

	if (nread != sizeof(struct input_event)) {
		xlog("DEVINPUT %s read invalid size - not a /dev/input/event file?", di->name);
		pthread_exit(NULL);
	}

	if (di->event.type != EV_SYN)
		xdebug("DEVINPUT %s type=%d code=%d value=%d", di->name, di->event.type, di->event.code, di->event.value);
}

static void mouse(devinput_t *di) {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL))
		return xlog("DEVINPUT Error setting pthread_setcancelstate");

	while (1) {
		devinput_read(di);

		// wheel scroll
		if (di->event.type == EV_REL && di->event.code == 8) {
			switch (di->event.value) {
			case -1:
				di->key = KEY_VOLUMEDOWN;
				devinput_handle(di);
				continue;
			case 1:
				di->key = KEY_VOLUMEUP;
				devinput_handle(di);
				continue;
			default:
			}
		}

		// button press
		if (di->event.type == EV_KEY && di->event.value == 1) {
			switch (di->event.code) {
			case 272: // left
				di->key = KEY_PAUSE;
				devinput_handle(di);
				continue;
			case 273: // right
				di->key = KEY_NEXTSONG;
				devinput_handle(di);
				continue;
			case 274: // wheel
				di->key = KEY_CHANNEL;
				devinput_handle(di);
				continue;
			default:
			}
		}
	}
}

static void infrared(devinput_t *di) {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL))
		return xlog("DEVINPUT Error setting pthread_setcancelstate");

	while (1) {
		devinput_read(di);

		if (di->event.type != EV_KEY)
			continue; // ignore others

		int seq = 0;
		switch (di->event.value) {
		case 0: // RELEASE
			seq = 0;
			continue;
		case 1: // PRESS
			seq = 0;
			break;
		case 2: // REPEAT
			if (seq++ < 4)
				continue; // skip the always coming first repeat, bug ???
			break;
		default:
		}

		di->key = di->event.code;
		devinput_handle(di);
	}
}

static void rotary_axis(devinput_t *di) {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL))
		return xlog("DEVINPUT Error setting pthread_setcancelstate");

	while (1) {
		devinput_read(di);

		if (di->event.type != EV_REL)
			continue; // ignore others

		switch (di->event.value) {
		case -1:
			di->key = KEY_VOLUMEDOWN;
			devinput_handle(di);
			continue;
		case 1:
			di->key = KEY_VOLUMEUP;
			devinput_handle(di);
			continue;
		default:
		}
	}
}

static void rotary_button(devinput_t *di) {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL))
		return xlog("DEVINPUT Error setting pthread_setcancelstate");

	while (1) {
		devinput_read(di);

		if (di->event.type != EV_KEY)
			continue; // ignore others

		di->key = di->event.code;
		if (di->event.value == 1)
			devinput_handle(di); // only KEYDOWN event
	}
}

static devinput_t* devinput_init(const char *device, reader_t reader) {
	// check if device exists and we can access it
	if (access(device, F_OK) < 0) {
		xlog("DEVINPUT unable to access %s", device);
		return NULL;
	}

	devinput_t *di = calloc(1, sizeof(devinput_t));
	di->device = device;

	// open device
	di->fd = open(di->device, O_RDONLY);
	if (di->fd < 0) {
		xlog("DEVINPUT unable to open %s", di->device);
		return NULL;
	}

	// get device name
	ioctl(di->fd, EVIOCGNAME(sizeof(di->name)), di->name);
	xlog("DEVINPUT reading from %s (%s)", di->device, di->name);

	// start reader thread
	if (pthread_create(&di->thread, NULL, (void* (*)(void*)) reader, (void*) di)) {
		xlog("DEVINPUT Error creating %s reader thread", di->device);
		return NULL;
	}

	return di;
}

static void devinput_stop(devinput_t *di) {
	if (!di)
		return;

	if (di->thread)
		if (pthread_cancel(di->thread))
			xerr("DEVINPUT Error canceling thread");

	if (di->thread)
		if (pthread_join(di->thread, NULL))
			xerr("DEVINPUT Error joining thread");

	if (di->fd)
		close(di->fd);

	free(di);
}

static int init() {
	xlog("DEVINPUT test key=%d name=%s", 128, get_name(128));
	xlog("DEVINPUT test name=%s key=%d", "KEY_PLAY", get_key("KEY_PLAY"));

	mo = devinput_init(DEVINPUT_MO, &mouse);
	ir = devinput_init(DEVINPUT_IR, &infrared);
	ra = devinput_init(DEVINPUT_RA, &rotary_axis);
	rb = devinput_init(DEVINPUT_RB, &rotary_button);

	return 0;
}

static void stop() {
	devinput_stop(mo);
	devinput_stop(ir);
	devinput_stop(ra);
	devinput_stop(rb);
}

MCP_REGISTER(devinput, 5, &init, &stop, NULL, NULL);
