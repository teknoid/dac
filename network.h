#include <sys/socket.h>
#include <arpa/inet.h>

#define NETWORK_LINEBUF			2048
#define NETWORK_DESCRIPTION		64

typedef struct _server server_t;
typedef struct _connection connection_t;
typedef void (*handler_t)(connection_t *conn);

typedef struct description_t {
	uint64_t mac;
	char description[NETWORK_DESCRIPTION + 1];
} description_t;

struct _server {
	const char *description;
	const char *prompt;
	int sock;
	int port;
	pthread_t thread;
	handler_t handler;
	struct sockaddr address;
	socklen_t addr_len;
};

struct _connection {
	const char *description;
	const char *prompt;
	int sock;
	pthread_t thread;
	handler_t handler;
	struct sockaddr address;
	socklen_t addr_len;
	char ip[16];
	FILE *stream;
	FILE *trace;
	char line[NETWORK_LINEBUF + 1];
	char copy[NETWORK_LINEBUF + 1];
	unsigned int line_count;
};

int load_ethers();
int load_ieee();

const char* resolve_ip(const char *hostname);
const char* get_ieee_ou(uint64_t mac);
const char* get_ethers_name(uint64_t mac);

uint64_t getmac(const char *device);
uint64_t string2mac(const char *mac);

void mac2string(char *smac, uint64_t mac);
void mac2name(char *name, uint64_t mac, size_t size);
void mac2name_grep(char *buf, uint64_t mac, size_t size);
void mac2ou(char *ou, uint64_t mac, size_t size);
void mac2ou_grep(char *ou, uint64_t mac, size_t size);

int network_server(server_t *server, handler_t handler, int port, const char *description, const char *prompt);
int network_popen(server_t *local, handler_t handler, const char *command, const char *description);
int network_socket_nb(const char *addr, const char *port);
