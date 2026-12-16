#ifndef MPD_HOST
#define MPD_HOST				"localhost"
#endif

#ifndef MPD_PORT
#define MPD_PORT				6600
#endif

#ifndef MUSIC
#define MUSIC					"/var/lib/mpd/music/"
#endif

#define EXTERNAL 				"/usr/local/bin/mpd-external.sh"

typedef struct playlist_t {
	int key;
	int pos;
	char *name;
	char *path;
} playlist_t;

void mpd_power();
void mpd_handle(int);
