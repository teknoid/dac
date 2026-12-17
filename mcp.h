#include <pthread.h>

#include "target.h"

// register a module in the MCP's execution context
#define MCP_REGISTER(name, prio, init, stop, loop, cons) \
  static void __attribute__((constructor(102 + prio))) register_##name(void) \
  { mcp_register(""#name"", prio, init, stop, loop, cons); };

typedef int (*init_t)();
typedef void (*stop_t)();
typedef void (*loop_t)();
typedef void (*cons_t)(FILE *stream, char *line);
typedef struct _mcp_module mcp_module_t;

struct _mcp_module {
	const char *name;
	init_t init;
	stop_t stop;
	loop_t loop;
	cons_t cons;
	pthread_t thread;
	mcp_module_t *next;
};

typedef struct mcp_state_t {
	char hostname[64];
	uint64_t mac;
	uint32_t id;
	pid_t pid;
	int notify_led;
	int notify_lcd;
	int notify_mqtt;
	int notify_sound;
	int notify_desktop;
	time_t last_notify;
} mcp_state_t;
extern mcp_state_t *mcp;

void mcp_register(const char *name, const int prio, const init_t init, const stop_t stop, const loop_t loop, const cons_t cons);
void mcp_notify(const char *title, const char *text, const char *sound, const char color);
void mcp_init();
void mcp_stop();
void mcp_loop();
int mcp_main(int argc, char **argv);
