#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

#include "network.h"
#include "console.h"
#include "utils.h"
#include "mcp.h"

#define PORT					6666

// console chain and actual console
static console_t *chain = NULL, *console = NULL;

// console server
static server_t server;

void console_register(const char *name, const chandler_t handler) {
	console_t *c_new = calloc(1, sizeof(console_t));

	c_new->name = name;
	c_new->handler = handler;
	c_new->next = NULL;

	if (chain == NULL)
		// this is the head
		chain = c_new;
	else {
		// append to last in chain
		console_t *c = chain;
		while (c->next != NULL)
			c = c->next;
		c->next = c_new;
	}

	xlog("CONSOLE registered %s", name);
}

static int handler(connection_t *conn) {
	console_t *c;

	// no input
	if (!strlen(conn->line)) {
		fprintf(conn->stream, "%s> ", console ? console->name : "");
		fflush(conn->stream);
		return 0;
	}

	// quit or exit
	if (strlen(conn->line) == 1 && (conn->line[0] == 'q' || conn->line[0] == 'x')) {
		if (console != NULL) {
			console = NULL;
			fprintf(conn->stream, "> ");
			fflush(conn->stream);
			return 0;
		} else
			return shutdown(conn->sock, SHUT_RDWR);
	}

	// forward command to actual console
	if (console) {
		(console->handler)(conn);
		fprintf(conn->stream, "%s> ", console->name);
		fflush(conn->stream);
		return 0;
	}

	// show available consoles
	if (strlen(conn->line) == 1 && conn->line[0] == '?') {
		c = chain;
		while (c != NULL) {
			fprintf(conn->stream, "%s ", c->name);
			c = c->next;
		}
		fprintf(conn->stream, "\n> ");
		fflush(conn->stream);
		return 0;
	}

	// switch actual console
	c = chain;
	while (c != NULL) {
		if (!strcmp(c->name, conn->line)) {
			console = c;
			fprintf(conn->stream, "%s> ", console->name);
			fflush(conn->stream);
			return 0;
		}
		c = c->next;
	}

	// forward command to all consoles
	c = chain;
	while (c != NULL) {
		(c->handler)(conn);
		c = c->next;
	}
	fprintf(conn->stream, "> ");
	fflush(conn->stream);

	return 0;
}

static int init() {
	network_server(&server, "console", PORT, '>', &handler);
	return 0;
}

static void stop() {
	if (server.thread) {
		pthread_cancel(server.thread);
		pthread_join(server.thread, NULL);
	}

	if (server.sock)
		close(server.sock);
}

MCP_REGISTER(console, 1, &init, &stop, NULL);
