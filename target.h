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
#define SOLAR
#define FLAMINGO
#define TASMOTA
#define LCD
#define LEDSTRIP
#define I2C						"/dev/i2c-3"
#define APLAY_OPTIONS			"-q -D hw:CARD=Device"
#define APLAY_DIRECTORY 		"/home/hje/sounds/16"
#define DBUS					"DISPLAY=:0 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"
#define NOTIFY_SEND				"/usr/bin/notify-send -t 20000 -i /home/hje/Pictures/icons/mosquitto.png"
#define MIXER					"/usr/bin/amixer -q -D hw:CARD=USB2496play set PCM"
#define TVOC					(tasmota_get_by_id(DEVKIT1) ? tasmota_get_by_id(DEVKIT1)->sgp41_tvoc : UINT16_MAX)
#define TEMP_IN					(tasmota_get_by_id(DEVKIT1) ? tasmota_get_by_id(DEVKIT1)->htu21_temp : UINT16_MAX)
#define TEMP_OUT				(tasmota_get_by_id(CARPORT) ? tasmota_get_by_id(CARPORT)->sht31_temp : UINT16_MAX)
#define HUMI					(tasmota_get_by_id(CARPORT) ? tasmota_get_by_id(CARPORT)->sht31_humi : UINT16_MAX)
#define LUMI					(tasmota_get_by_id(CARPORT) ? tasmota_get_by_id(CARPORT)->bh1750_lux : UINT16_MAX)
#define SUNDOWN					25
#define SUNRISE					50
#endif

#ifdef ODROID
#define SOLAR
#define FLAMINGO
#define TASMOTA
#define LEDSTRIP
#define NOTIFY(ti, tx, s, c)	mqtt_notify(ti, tx, s, c)
#define TVOC					(tasmota_get_by_id(DEVKIT1) ? tasmota_get_by_id(DEVKIT1)->sgp41_tvoc : UINT16_MAX)
#define TEMP_IN					(tasmota_get_by_id(DEVKIT1) ? tasmota_get_by_id(DEVKIT1)->htu21_temp : UINT16_MAX)
#define TEMP_OUT				(tasmota_get_by_id(CARPORT) ? tasmota_get_by_id(CARPORT)->sht31_temp : UINT16_MAX)
#define HUMI					(tasmota_get_by_id(CARPORT) ? tasmota_get_by_id(CARPORT)->sht31_humi : UINT16_MAX)
#define LUMI					(tasmota_get_by_id(CARPORT) ? tasmota_get_by_id(CARPORT)->bh1750_lux : UINT16_MAX)
#define SUNDOWN					25
#define SUNRISE					50
#endif

#ifdef PICAM
// /boot/firmware/config.txt: dtparam=i2c_vc=on
#define I2C						"/dev/i2c-0"
#define TEMP_IN					sensors->bmp085_temp
#define TEMP_OUT				sensors->bmp085_temp
#define LUMI					sensors->bh1750_lux
#define SUNDOWN					25
#define SUNRISE					50
#endif

#ifdef PIWOLF
#define DEVINPUT_IR				"/dev/input/infrared"
#endif

#ifdef SABRE18
#define DAC
#define DEVINPUT_IR				"/dev/input/infrared"
#endif

#ifdef SABRE28
#define DAC
#define I2C						"/dev/i2c-0"
#define DEVINPUT_IR				"/dev/input/infrared"
#define DEVINPUT_RA				"/dev/input/rotary_axis"
#define DEVINPUT_RB				"/dev/input/rotary_button"
#define DISPLAY					"/dev/tty1"
#endif

// run on tron12 - use sensors from picam
#ifdef SIMULATOR
#define TASMOTA
#define TEMP_IN					(tasmota_get_by_id(PICAM_SENSORS) ? tasmota_get_by_id(PICAM_SENSORS)->bmp085_temp : UINT16_MAX)
#define TEMP_OUT				(tasmota_get_by_id(PICAM_SENSORS) ? tasmota_get_by_id(PICAM_SENSORS)->bmp085_temp : UINT16_MAX)
#define LUMI					(tasmota_get_by_id(PICAM_SENSORS) ? tasmota_get_by_id(PICAM_SENSORS)->bh1750_lux : UINT16_MAX)
#endif

#ifdef LCD
#define I2C						"/dev/i2c-3"
#define APLAY_OPTIONS			"-q -D hw:CARD=Device"
#define APLAY_DIRECTORY 		"/home/hje/sounds/16"
#define DBUS					"DISPLAY=:0 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"
#define NOTIFY_SEND				"/usr/bin/notify-send -t 20000 -i /home/hje/Pictures/icons/mosquitto.png"
#endif
