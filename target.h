// --> set as compiler directive in Makefile
//#define ANUS
//#define TRON
//#define ODROID
//#define PICAM
//#define PIWOLF
//#define SABRE18
//#define SABRE28

#ifdef ANUS
#endif

#ifdef TRON
#define MPD
#define SOLAR
#define TASMOTA
#define FLAMINGO
#define LEDSTRIP
#define I2C						"/dev/i2c-3"
#define APLAY_OPTIONS			"-q -D hw:CARD=Device"
#define APLAY_DIRECTORY 		"/home/hje/sounds/16"
#define DBUS					"DISPLAY=:0 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"
#define NOTIFY_SEND				"/usr/bin/notify-send -t 20000 -i /home/hje/Pictures/icons/mosquitto.png"
#define MIXER					"/usr/bin/amixer -q -D hw:CARD=USB2496play set PCM"
#define TCPDUMP_PORT			7777
#define SUNDOWN					25
#define SUNRISE					50
#endif

#ifdef ODROID
#define SOLAR
#define TASMOTA
#define FLAMINGO
#define LEDSTRIP
#define NETWORK_DEVICE			"end0"
#define TCPDUMP_POPEN			"/usr/bin/tcpdump -nevi wlx984827ec6e9f"
#define NOTIFY(ti, tx, s, c)	mqtt_notify(ti, tx, s, c)
#define SUNDOWN					25
#define SUNRISE					50
#endif

#ifdef PICAM
// /boot/firmware/config.txt: dtparam=i2c_vc=on
#define I2C						"/dev/i2c-0"
#define SUNDOWN					25
#define SUNRISE					50
#endif

#ifdef PIWOLF
#define MPD
#define TASMOTA
#define DEVINPUT_IR				"/dev/input/infrared"
#endif

#ifdef SABRE18
#define MPD
#define TASMOTA
#define NETWORK_DEVICE			"end0"
#define DEVINPUT_IR				"/dev/input/infrared"
#endif

#ifdef SABRE28
#define MPD
#define TASMOTA
#define I2C						"/dev/i2c-0"
#define NETWORK_DEVICE			"end0"
#define DEVINPUT_IR				"/dev/input/infrared"
#define DEVINPUT_RA				"/dev/input/rotary_axis"
#define DEVINPUT_RB				"/dev/input/rotary_button"
#define DISPLAY					"/dev/tty1"
#endif

#ifdef LCD
#define I2C						"/dev/i2c-3"
#define APLAY_OPTIONS			"-q -D hw:CARD=Device"
#define APLAY_DIRECTORY 		"/home/hje/sounds/16"
#define DBUS					"DISPLAY=:0 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"
#define NOTIFY_SEND				"/usr/bin/notify-send -t 20000 -i /home/hje/Pictures/icons/mosquitto.png"
#endif

#ifndef STATE
#define STATE					"/var/lib/mcp"
#endif

#ifndef RUN
#define RUN						"/run/mcp"
#endif

#ifndef TMP
#define TMP						"/tmp"
#endif

#ifndef RAM
#define RAM						"/ram"
#endif

#ifndef WORK
#define WORK					"/work"
#endif

#ifndef NETWORK_DEVICE
#define NETWORK_DEVICE			"eth0"
#endif

#ifndef NOTIFY
#define NOTIFY(ti, tx, s, c)	mcp_notify(ti, tx, s, c)
#endif
