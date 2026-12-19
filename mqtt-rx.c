/*****************************************************************************

 mqtt receiver based on simple_subscriber.c
 https://github.com/LiamBindle/MQTT-C

 ****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>

#include <mqttc.h>
#include <frozen.h>

#include "tasmota.h"
#include "network.h"
#include "sensors.h"
#include "notify.h"
#include "solar.h"
#include "utils.h"
#include "mqtt.h"
#include "mcp.h"

#ifndef MQTT_HOST
#define	MQTT_HOST				"mqtt"
#endif

#ifndef MQTT_PORT
#define MQTT_PORT				"1883"
#endif

#define MAC_HANDY				0xfc539ea93ac5
#define DARKNESS				50

static struct mqtt_client *client = NULL;
static uint8_t sendbuf[4096];
static uint8_t recvbuf[1024];

static void dump(const char *prefix, struct mqtt_response_publish *p) {
	char *t = make_string(p->topic_name, p->topic_name_size);
	char *m = make_string(p->application_message, p->application_message_size);
	xlog("%s topic('%s') = %s", prefix, t, m);
	free(t);
	free(m);
}

// network/dhcp/fc:53:9e:a9:3a:c5 old 192.168.25.83 2023-04-02 13:16:40 (gigaset-hje)
//              ^^^^^^^^^^^^^^^^^
static uint64_t get_mac(const char *topic, size_t size) {
	int slash1 = 0, slash2 = 0;

	for (int i = 0; i < size; i++)
		if (topic[i] == '/') {
			if (!slash1)
				slash1 = i;
			else if (!slash2)
				slash2 = i;
		}

	if (slash1 && slash2 && ((size - slash2) == 18)) {
		const char *c = topic + slash2 + 1;
		uint64_t x = string2mac(c);
		return x;
	}

	return 0;
}

static int dispatch_notification(struct mqtt_response_publish *p) {
	const char *topic = p->topic_name;

	unsigned int id = 0;
	sscanf(topic, TOPIC_NOTIFY SLASH "%x", &id);
	if (id == mcp->id)
		return 0; // notification by myself

	const char *message = p->application_message;
	size_t msize = p->application_message_size;

	// !!! not using %s here - reads one word and stops at white space !!!
	char *title = NULL, *text = NULL, *sound = NULL, color = 0;
	json_scanf(message, msize, "{title:%Q, text:%Q, sound:%Q, color:%c}", &title, &text, &sound, color);

	notify(title, text, sound, color);

	free(title);
	free(text);
	free(sound);

	return 0;
}

static int dispatch_rtl433(struct mqtt_response_publish *p) {
	const char *message = p->application_message;
	size_t msize = p->application_message_size;

	char model[BUF32];
	int id = 0, humi = 0;
	float temp = 0.0;

	int nexus = starts_with(TOPIC_RTL433 SLASH "Nexus-TH", p->topic_name, p->topic_name_size);
	int prologue = starts_with(TOPIC_RTL433 SLASH "Prologue-TH", p->topic_name, p->topic_name_size);
	int lacrosse = starts_with(TOPIC_RTL433 SLASH "LaCrosse-TX141THBv2", p->topic_name, p->topic_name_size);
	int tfa = starts_with(TOPIC_RTL433 SLASH "TFA-303221", p->topic_name, p->topic_name_size);

	if (nexus || prologue || lacrosse || tfa) {
		json_scanf(message, msize, "{model:%s, id:%d, temperature_C:%f, humidity:%d}", &model, &id, &temp, &humi);
		xdebug("MQTT-RX RTL433 temp=%.1f°C humi=%d%% id=%d model=%s", temp, humi, id, model);
#ifdef PICAM
		sensor->tout = temp;
		sensor->hout = humi;
#endif
	}

	return 0;
}

static int dispatch_network(struct mqtt_response_publish *p) {
	const char *topic = p->topic_name;
	uint16_t tsize = p->topic_name_size;

	uint64_t mac = get_mac(topic, tsize);
	char *message = make_string(p->application_message, p->application_message_size);
	xlog("MQTT-RX network 0x%lx %s", mac, message);
	free(message);

	// switch HOFLICHT on if darkness and handy logs into wlan
	if (mac == MAC_HANDY) {
#ifdef TASMOTA
		tasmota_t *t = tasmota_get_by_id(CARPORT);
		if (t && t->bh1750_lux < DARKNESS)
			tasmota_power(HOFLICHT, 0, 1);
#endif
	}

	return 0;
}

static int dispatch_tasmota(struct mqtt_response_publish *p) {
#ifdef TASMOTA
	tasmota_dispatch(p->topic_name, p->topic_name_size, p->application_message, p->application_message_size);
#endif
	return 0;
}

static int dispatch_sensor(struct mqtt_response_publish *p) {
	// dummy dispatcher for picam sensors
	return 0;
}

static int dispatch_solar(struct mqtt_response_publish *p) {
#ifdef SOLAR
	solar_dispatch(p->topic_name, p->topic_name_size, p->application_message, p->application_message_size);
#endif
	return 0;
}

static int dispatch(struct mqtt_response_publish *p) {
	// dump("MQTT-RX", p);

	// RTL433
	if (starts_with(TOPIC_RTL433, p->topic_name, p->topic_name_size))
		return dispatch_rtl433(p);

	// notifications
	if (starts_with(TOPIC_NOTIFY, p->topic_name, p->topic_name_size))
		return dispatch_notification(p);

	// network
	if (starts_with(TOPIC_NETWORK, p->topic_name, p->topic_name_size))
		return dispatch_network(p);

	// sensor
	if (starts_with(TOPIC_SENSOR, p->topic_name, p->topic_name_size))
		return dispatch_sensor(p);

	// solar
	if (starts_with(TOPIC_SOLAR, p->topic_name, p->topic_name_size))
		return dispatch_solar(p);

	// tasmota TASMOTA
	if (starts_with(TOPIC_TASMOTA, p->topic_name, p->topic_name_size))
		return dispatch_tasmota(p);

	// tasmota TELE
	if (starts_with(TOPIC_TELE, p->topic_name, p->topic_name_size))
		return dispatch_tasmota(p);

	// tasmota CMND
	if (starts_with(TOPIC_CMND, p->topic_name, p->topic_name_size))
		return dispatch_tasmota(p);

	// tasmota STAT
	if (starts_with(TOPIC_STAT, p->topic_name, p->topic_name_size))
		return dispatch_tasmota(p);

	// TODO tasmota/discovery

	dump("MQTT-RX no dispatcher for message", p);

	return 0;
}

static void callback(void **unused, struct mqtt_response_publish *p) {
	dispatch(p);
}

static void loop() {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL))
		return xlog("Error setting pthread_setcancelstate");

	while (1) {
		mqtt_sync(client);
		msleep(500);
	}
}

static int init() {
	uint8_t connect_flags = MQTT_CONNECT_CLEAN_SESSION;
	char client_id[BUF128 + 1];
	snprintf(client_id, BUF128, "%s-mcp-rx-%d", mcp->hostname, mcp->pid);

	client = malloc(sizeof(*client));
	ZEROP(client);
	client->keep_alive = 30;

	// TODO kein fehler wenn nicht erreichbar --> DAC sysmon ausserhalb Gartenstrasse etc...

	int fd = network_socket_nb(MQTT_HOST, MQTT_PORT);
	if (fd == -1)
		return xerr("MQTT-RX Failed to open socket: ");

	mqtt_init(client, fd, sendbuf, sizeof(sendbuf), recvbuf, sizeof(recvbuf), callback);
	mqtt_connect(client, client_id, NULL, NULL, 0, NULL, NULL, connect_flags, 400);

	if (client->error != MQTT_OK)
		return xerr("MQTT-RX %s", mqtt_error_str(client->error));

#ifdef PIWOLF
	mqtt_subscribe(client, "stat/91E7F4/RESULT", 0);
#endif

#ifdef SABRE18
	mqtt_subscribe(client, "stat/91E7F4/RESULT", 0);
#endif

#ifdef SABRE28
	mqtt_subscribe(client, "stat/91E7F4/RESULT", 0);
#endif

#ifdef MQTT_SUBSCIBE_ALL
	mqtt_subscribe(client, "#", 0);
#endif

	mqtt_sync(client);
	if (client->error != MQTT_OK)
		return xerr("MQTT-RX %s", mqtt_error_str(client->error));

	return 0;
}

static void stop() {
	mqtt_sync(client);
	if (client && client->socketfd > 0)
		close(client->socketfd);
}

int subscribe(const char *topic) {
	if (!client)
		return xerr("MQTT-RX cannot subscribe to %s, client is NULL", topic);

	return mqtt_subscribe(client, topic, 0);
}

MCP_REGISTER(mqtt_rx, 2, &init, &stop, &loop, NULL);
