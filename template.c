// gcc -Wall -DTEMPLATE_MAIN -I./include -o template mcp.c utils.c network.c template.c

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

#include "utils.h"
#include "mcp.h"

static void command(int x) {
	xlog("TEMPLATE executing command with %d", x);
}

static void console(FILE *stream, char *line) {
	char *cmnd = strtok_r(line, SPACE, &line);
	char *arg1 = strtok_r(NULL, SPACE, &line);

	switch (cmnd[0]) {
	case 'c':
		int x = arg1 ? atoi(arg1) : 0;
		return command(x);
	default:
		fprintf(stream, "TEMPLATE unknown command %s\n", line);
		fflush(stream);
	}
}

static void loop() {
	if (pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL))
		return xlog("Error setting pthread_setcancelstate");

	while (1) {
		sleep(1);
		// do some fancy stuff in a loop
		xlog("TEMPLATE loop");
	}
}

static int init() {
	xlog("TEMPLATE init");
	// initialize this module
	return 0;
}

static void stop() {
	xlog("TEMPLATE stop");
	// stop and destroy this module
}

static int test() {
	xlog("TEMPLATE module test code");
	return 0;
}

int template_main(int argc, char **argv) {
	set_xlog(XLOG_STDOUT);
	set_debug(1);

	int c;
	while ((c = getopt(argc, argv, "lt")) != -1) {
		switch (c) {
		case 'l':
			return mcp_main(argc, argv);
		case 't':
			return test();
		default:
// TODO help
			xlog("TEMPLATE unknown getopt %c", c);
		}
	}

	xlog("TEMPLATE main()");
	return 0;
}

#ifdef TEMPLATE_MAIN
int main(int argc, char **argv) {
	return template_main(argc, argv);
}
#endif

MCP_REGISTER(template, 99, &init, &stop, &loop, &console);
