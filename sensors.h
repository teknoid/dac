// abstract sensors
typedef struct sensors_t {
	float tin;
	float tout;
	float hin;
	float hout;
	float baro;
	unsigned int lumi;
	unsigned int tvoc;
} sensors_t;

extern sensors_t *sensor, *sensor0, *sensor6, *sensor12, *sensor18;
