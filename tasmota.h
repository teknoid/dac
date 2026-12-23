#include "tasmota-devices.h"

// 1-4 plus 0 if device has only one relay
#define RELAY_MAX			5

typedef struct tasmota_config_t {
	const unsigned int id;
	const unsigned int relay;
	const unsigned int t1;
	const unsigned int t1b;
	const unsigned int t2;
	const unsigned int t2b;
	const unsigned int t3;
	const unsigned int t3b;
	const unsigned int t4;
	const unsigned int t4b;
	const unsigned int timer;
} tasmota_config_t;

typedef struct _tasmota tasmota_t;

struct _tasmota {
	unsigned int id;
	unsigned int online;
	char *name;
	tasmota_t *next;

	// saved power states
	unsigned int relay[RELAY_MAX];

	// shutter position
	unsigned int position;
	unsigned int timer;

	// analog inputs
	int a0;
	int a1;
	int a2;
	int a3;

	// ESP32 Chip Temperature
	float esp32_temp;

	// DS18B20 temperature sensor
	uint32_t ds18b20_id;
	float ds18b20_temp;

	// BH1750 luminousity
	uint16_t bh1750_lux;

	// BMP085 temperature + barometric pressure
	float bmp085_temp;
	float bmp085_baro;

	// BMP280 temperature + barometric pressure
	float bmp280_temp;
	float bmp280_baro;

	// SHT31 temperature + humidity
	float sht31_humi;
	float sht31_temp;
	float sht31_dew;

	// HTU21 temperature + humidity
	float htu21_humi;
	float htu21_temp;
	float htu21_dew;

	// AHT2X temperature + humidity
	float aht2x_humi;
	float aht2x_temp;
	float aht2x_dew;

	// GP8403 I2C DAC
	int gp8403_vc0;
	int gp8403_vc1;
	int gp8403_pc0;
	int gp8403_pc1;

	// SGP30 Air Quality Sensor
	uint32_t sgp30_eco2;
	uint32_t sgp30_tvoc;

	// SGP41 Air Quality Sensor
	uint32_t sgp41_nox;
	uint32_t sgp41_tvoc;
};

int openbeken_power_toggle(unsigned int id);
int openbeken_power(unsigned int id, int p);
int openbeken_color(unsigned int id, int r, int g, int b);
int openbeken_dimmer(unsigned int id, int d);
int openbeken_set(unsigned int id, int channel, int value);

int tasmota_power(unsigned int id, int relay, int power);
int tasmota_power_on(unsigned int id);
int tasmota_power_off(unsigned int id);
int tasmota_power_ask(unsigned int id, int relay);
int tasmota_status_ask(unsigned int id, int status);

int tasmota_xmas(int power);
int tasmota_shutter(unsigned int, unsigned int);
int tasmota_dispatch(const char *topic, uint16_t tsize, const char *message, size_t msize);

void tasmota_lcd_print(const char *title, const char *text);

tasmota_t* tasmota_get_by_id(unsigned int id);
tasmota_t* tasmota_get_by_name(const char *name);
