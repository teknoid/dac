#include <pthread.h>

#include "target.h"

#define SLASH			"/"

#ifndef STATE
#define STATE			"/var/lib/mcp"
#endif

#ifndef RUN
#define RUN				"/run/mcp"
#endif

#ifndef TMP
#define TMP				"/tmp"
#endif

#ifndef RAM
#define RAM				"/ram"
#endif

#ifndef WORK
#define WORK			"/work"
#endif

#ifndef NOTIFY
#define NOTIFY(ti, tx, s, c)	mcp_notify(ti, tx, s, c)
#endif

// register a module in the MCP's execution context
#define MCP_REGISTER(name, prio, init, stop, loop) \
  static void __attribute__((constructor(102 + prio))) register_##name(void) \
  { mcp_register("\""#name"\"", prio, init, stop, loop); };

typedef int (*init_t)();
typedef void (*stop_t)();
typedef void (*loop_t)();
typedef struct _mcp_module mcp_module_t;

struct _mcp_module {
	const char *name;
	init_t init;
	stop_t stop;
	loop_t loop;
	pthread_t thread;
	mcp_module_t *next;
};

typedef struct mcp_state_t {
	char hostname[64];
	pid_t pid;
	int notify_led;
	int notify_lcd;
	int notify_sound;
	int notify_desktop;
	time_t last_notify;
} mcp_state_t;
extern mcp_state_t *mcp;

typedef struct mcp_config_t {
//	int interactive;
} mcp_config_t;
extern mcp_config_t *cfg;

void mcp_register(const char*, const int, const init_t, const stop_t, const loop_t);
void mcp_notify(const char *title, const char *text, const char *sound, const char color);
void mcp_init();
void mcp_stop();
void mcp_loop();
int mcp_main(int argc, char **argv);
