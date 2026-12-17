/*****************************************************************************

 mqtt publisher based on simple_publisher.c
 https://github.com/LiamBindle/MQTT-C

 ****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>

#include <mqttc.h>

#include "network.h"
#include "utils.h"
#include "mqtt.h"
#include "mcp.h"

#ifndef MQTT_HOST
#define	MQTT_HOST				"mqtt"
#endif

#ifndef MQTT_PORT
#define MQTT_PORT				"1883"
#endif

static struct mqtt_client *client = NULL;
static uint8_t sendbuf[4096];
static uint8_t recvbuf[1024];

static void loop() {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL))
		return xlog("Error setting pthread_setcancelstate");

	while (1) {
		mqtt_sync(client);
		msleep(500);
	}
}

static int init() {
	xlog("MQTT-TX init()");

	uint8_t connect_flags = MQTT_CONNECT_CLEAN_SESSION;
	char client_id[BUF128 + 1];
	snprintf(client_id, BUF128, "%s-mcp-tx-%d", mcp->hostname, mcp->pid);

	if (!client)
		client = malloc(sizeof(*client));
	else
		close(client->socketfd);

	ZEROP(client);
	client->keep_alive = 30;

	// create new socket
	int fd = network_socket_nb(MQTT_HOST, MQTT_PORT);
	if (fd == -1)
		return xerr("MQTT-TX Failed to open socket: ");

	mqtt_init(client, fd, sendbuf, sizeof(sendbuf), recvbuf, sizeof(recvbuf), NULL);
	mqtt_connect(client, client_id, NULL, NULL, 0, NULL, NULL, connect_flags, 400);
	mqtt_sync(client);

	// TODO kein fehler wenn nicht erreichbar --> DAC sysmon ausserhalb Gartenstrasse etc...

	if (client->error != MQTT_OK)
		return xerr("MQTT-TX %s\n", mqtt_error_str(client->error));

	return 0;
}

static void stop() {
	mqtt_sync(client);
	if (client && client->socketfd > 0)
		close(client->socketfd);
}

int publish(const char *topic, const char *message, int retain) {
	int rc = 0;

// xlog("MQTT-TX publish topic('%s') = %s", topic, message);

	if (!client)
		return xerr("MQTT-TX cannot publish to %s, client is NULL", topic);

	/* check that we don't have any errors */
	if (client->error != MQTT_OK)
		init();

	uint8_t flags = MQTT_PUBLISH_QOS_0;
	if (retain)
		flags |= MQTT_PUBLISH_RETAIN;

	if (message)
		rc = mqtt_publish(client, topic, message, strlen(message), flags);
	else
		rc = mqtt_publish(client, topic, "", 0, flags);

	if (rc != MQTT_OK)
		return xerr("MQTT-TX %s\n", mqtt_error_str(client->error));

	return mqtt_sync(client);
}

int mqtt_notify(const char *tit, const char *txt, const char *snd, const char color) {
	char topic[BUF32 + 1], message[BUF256 + 1];

	char *rtit = string_replace_char(tit, '\"', ' ');
	rtit = string_replace_char(rtit, '\\', ' ');
	char *rtxt = string_replace_char(txt, '\"', ' ');
	rtxt = string_replace_char(rtxt, '\\', ' ');

#define JSON "{\"title\":\"%s\", \"text\":\"%s\", \"sound\":\"%s\", \"color\":\"%c\"}"

	snprintf(topic, BUF32, TOPIC_NOTIFICATION SLASH "%06X", mcp->id);
	snprintf(message, BUF256, JSON, rtit, rtxt, snd ? snd : "", color ? color : ' ');
	return publish(topic, message, 0);
}

MCP_REGISTER(mqtt_tx, 2, &init, &stop, &loop, NULL);
