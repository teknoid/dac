#include <time.h>

#define SLASH					"/"
#define COMMA					","
#define SPACE					" "

#define JSON_KEY(k)				"\"" k "\""
#define JSON_INT(k)				"\"" k "\":%d"
#define JSON_FLOAT(k)			"\"" k "\":%.1f"

#define XLOG_NONE				0
#define XLOG_STDOUT				1
#define XLOG_SYSLOG				2
#define XLOG_FILE				3

#define BUF256					256
#define BUF128					128
#define BUF64					64
#define BUF32					32
#define BUF16					16

#define msleep(x)				usleep(x * 1000)

#define EMPTY(s)				(s == NULL || strlen(s) == 0)

#define SPACEMASK32				0x01010101
#define SPACEMASK64				0x0101010101010101

#define ARRAY_SIZE(x)			(sizeof(x) / sizeof(x[0]))

#define ZEROP(x)				memset((void*) x, 0, sizeof(*x))
#define ZERO(x)					memset((void*) &x, 0, sizeof(x))

#define SWAP16(x)				x = (((x << 8) & 0xff00) | ((x >> 8) & 0x00ff))
#define SWAP32(x)				x = (((x << 16) & 0xffff0000) | ((x >> 16) & 0x0000ffff))

#define FLOAT10(x)				((float) x / 10.0)
#define FLOAT60(x)				((float) x / 60.0)
#define FLOAT100(x)				((float) x / 100.0)

#define IN(x, y)				(-y < x && x < y)
#define OUT(x, y)				(x < -y && y < x)

#define HICUT(x, y)				if (x > y) x = y;
#define LOCUT(x, y)				if (x < y) x = y;

#define SHAPE(x, y)				if (-y < x && x < y) x = y;
#define ZSHAPE(x, y)			if (-y < x && x < y) x = 0;

#define ROUND5(x)				(-3  < ((x) % 5)   && ((x) % 5)   < 3)  ? ((x) / 5   * 5)   : ((x) / 5   * 5   + 5)
#define ROUND10(x)				(-5  < ((x) % 10)  && ((x) % 10)  < 5)  ? ((x) / 10  * 10)  : ((x) / 10  * 10  + 10)
#define ROUND100(x)				(-50 < ((x) % 100) && ((x) % 100) < 50) ? ((x) / 100 * 100) : ((x) / 100 * 100 + 100)

#define CUT(x, y) \
		if (x > 0 && x > y) \
			x = y; \
		if (x < 0 && x < y) \
			x = y;

#define BYTE2BIN_PATTERN "%c%c%c%c%c%c%c%c"
#define BYTE2BIN(x)  \
  ((x) & 0x80 ? '1' : '0'), \
  ((x) & 0x40 ? '1' : '0'), \
  ((x) & 0x20 ? '1' : '0'), \
  ((x) & 0x10 ? '1' : '0'), \
  ((x) & 0x08 ? '1' : '0'), \
  ((x) & 0x04 ? '1' : '0'), \
  ((x) & 0x02 ? '1' : '0'), \
  ((x) & 0x01 ? '1' : '0')

#define BYTE2BIN_PATTERN16 "%c%c%c%c%c%c%c%c %c%c%c%c%c%c%c%c"
#define BYTE2BIN16(x)  \
  ((x) & 0x8000 ? '1' : '0'), \
  ((x) & 0x4000 ? '1' : '0'), \
  ((x) & 0x2000 ? '1' : '0'), \
  ((x) & 0x1000 ? '1' : '0'), \
  ((x) & 0x0800 ? '1' : '0'), \
  ((x) & 0x0400 ? '1' : '0'), \
  ((x) & 0x0200 ? '1' : '0'), \
  ((x) & 0x0100 ? '1' : '0'), \
  ((x) & 0x0080 ? '1' : '0'), \
  ((x) & 0x0040 ? '1' : '0'), \
  ((x) & 0x0020 ? '1' : '0'), \
  ((x) & 0x0010 ? '1' : '0'), \
  ((x) & 0x0008 ? '1' : '0'), \
  ((x) & 0x0004 ? '1' : '0'), \
  ((x) & 0x0002 ? '1' : '0'), \
  ((x) & 0x0001 ? '1' : '0')

#define MINLY					(now->tm_sec  == 0)
#define HOURLY					(now->tm_min  == 0 && now->tm_sec == 0)
#define DAILY					(now->tm_hour == 0 && now->tm_min == 0 && now->tm_sec == 0)

// loop control - store actual time
#define LOCALTIME \
		time_t ts_now = time(NULL); \
		struct tm tm_now, *now = &tm_now; \
		localtime_r(&ts_now, &tm_now);

// print time stamp when called - used to check multi-threaded execution order
#define MICROSECONDS(s) \
		struct timespec ts_micros; \
		clock_gettime(CLOCK_MONOTONIC, &ts_micros); \
		xlog("micros %-16s    %6d", s, ts_micros.tv_nsec / 1000);

// store time stamp
#define PROFILING_START \
		struct timespec ts_profiling; \
		int64_t ts_profiling_start, ts_profiling_end, ts_profiling_ns, ts_profiling_us, ts_profiling_ms; \
		clock_gettime(CLOCK_MONOTONIC, &ts_profiling); \
		ts_profiling_start = ts_profiling.tv_nsec;

// store time stamp again
#define PROFILING_RESTART \
		clock_gettime(CLOCK_MONOTONIC, &ts_profiling); \
		ts_profiling_start = ts_profiling.tv_nsec;

// print stored time stamp - used to calculate execution time
#define PROFILING_LOG(s) \
		clock_gettime(CLOCK_MONOTONIC, &ts_profiling); \
		ts_profiling_end = ts_profiling.tv_nsec; \
		ts_profiling_ns = ts_profiling_end - ts_profiling_start; \
		ts_profiling_us = ts_profiling_ns / 1000; \
		ts_profiling_ms = ts_profiling_us / 1000; \
		if (ts_profiling_ms) \
			xlog("profiling %-16s in %3dms", s, ts_profiling_ms); \
		else if (ts_profiling_us) \
			xlog("profiling %-16s in %3dus", s, ts_profiling_us); \
		else \
			xlog("profiling %-16s in %3dns", s, ts_profiling_ns);

int is_debug();
void set_debug(int debug);
void set_xlog(int output);
void xlog_close();
void xlog(const char *format, ...);
void xdebug(const char *format, ...);
int xerr(const char *format, ...);
int xerri(int ret, const char *format, ...);
void* xerrv(const char *format, ...);

void xlogl_start(char *line, const char *s);
void xlogl_bits(char *line, const char *name, int bits);
void xlogl_bits16(char *line, const char *name, int bits);
void xlogl_float(char *line, const char *name, float value);
void xlogl_float_b(char *line, const char *name, float value);
void xlogl_float_noise(char *line, float noise, int invers, const char *name, float value);
void xlogl_percent10(char *line, const char *name, int value);
void xlogl_int(char *line, const char *name, int value);
void xlogl_int_r(char *line, const char *name, int value);
void xlogl_int_y(char *line, const char *name, int value);
void xlogl_int_g(char *line, const char *name, int value);
void xlogl_int_b(char *line, const char *name, int value);
void xlogl_int_B(char *line, const char *name, int value);
void xlogl_int_noise(char *line, int noise, int invers, const char *name, int value);
void xlogl_end(char *line, size_t len, const char *s);

int elevate_realtime(int cpu);

// WARNING strings are malloc'd - take care of freeing them after usage
char* printbits64(uint64_t code, uint64_t spacemask);
char* printbits32(uint32_t code, uint32_t spacemask);
char* printbits(uint8_t value);

void hexdump(char *desc, void *addr, int len);

int starts_with(const char *pre, const char *str, size_t strsize);
int ends_with(const char *post, const char *str, size_t strsize);
char* make_string(const char *c, size_t t);
char* string_replace_char(const char *string, char x, char y);
void string_isvalid(char *string);
void string_isprint(char *string);
void decode_meta_utf8(char *string);

void create_sysfslike(char *dir, char *fname, char *fvalue, const char *fmt, ...);

int round5(int i);
int round10(int i);
int round100(int i);
int atoin(const char *s, int n);

int maximum(int, ...);
int average_non_zero(int array[], size_t size);

void append_timeframe(char *message, int sec);

int load_blob(const char *filename, void *data, size_t size);
int store_blob(const char *filename, void *data, size_t size);
int store_blob_offset(const char *filename, void *data, size_t rsize, int count, int offset);

void iaggregate_mams(void *src, void *min, void *avg, void *max, void *spread, int cols, int rows, int row, int count);
void iaggregate(void *dst, void *src, int cols, int rows);
void icumulate(void *dst, void *src, int cols, int rows);
void iadd(void *dst, void *src, int cols);
void isub(void *dst, void *src1, void *src2, int cols);
void iavg(void *dst, void *src1, void *src2, int cols);
void idelta(void *dst, void *src1, void *src2, int cols, int shape);
void idelta_x(void *dst, void *src1, void *src2, void *dc, void *ds, int cols, int shape);
void iahead(void *dst, void *src1, void *src2, int cols);
void islope(void *dst, void *src1, void *src2, int cols, int divisor);
void ivariance(void *dst, void *src1, void *src2, int cols);
void idiv_const(void *dst, int cols, int divisor);
void store_csv_header(const char *header, const char *filename);
void store_table_csv(void *table, int cols, int rows, const char *header, const char *filename);
void append_table_csv(void *table, int cols, int rows, int offset, const char *filename);
void append_line_csv(void *line, int cols, int offset, const char *filename);
void dump_table(void *table, int cols, int rows, int highlight_row, const char *title, const char *header);
void dump_array(void *array, int size, const char *idx, const char *title);

void store_array_json(void *array, int size, const char *header, const char *filename);
