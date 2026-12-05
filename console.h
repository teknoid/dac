typedef void (*chandler_t)(connection_t *conn);
typedef struct _console console_t;

struct _console {
	const char *name;
	FILE *stream;
	chandler_t handler;
	console_t *next;
};

void console_register(const char *name, const chandler_t handler);
