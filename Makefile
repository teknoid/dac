UNAME_M := $(shell uname -m)

CFLAGS = -Iinclude -Wall
#CFLAGS = -Iinclude -Wall -std=gnu99 -ggdb3 -Og
LIBS = -lpthread -lmpdclient -lFLAC -lid3tag -lmagic -lm

SRCS := $(shell find . -maxdepth 2 -name '*.c' | sort)
OBJS := $(patsubst %.c, %.o, $(SRCS))

# object collections for DAC, MQTT and SOLAR
COD		= mpd.o replaygain.o lib/mp3gain-id3.o lib/mp3gain-ape.o
COQ		= mqtt-rx.o mqtt-tx.o lib/mqtt.o lib/mqtt_pal.o
COS		= solar-collector.o solar-dispatcher.o mosmix.o solar-modbus.o sunspec.o
#COS	= solar-collector.o solar-dispatcher.o mosmix.o solar-api.o

COBJS-ANUS 		= mcp.o utils.o dac-alsa.o $(COD) 
COBJS-PIWOLF 	= mcp.o utils.o network.o console.o dac-piwolf.o devinput-infrared.o gpio-bcm2835.o $(COD)
COBJS-SABRE18	= mcp.o utils.o network.o console.o dac-es9018.o devinput-infrared.o gpio-sunxi.o $(COD)
COBJS-SABRE28	= mcp.o utils.o network.o console.o dac-es9028.o devinput-infrared.o gpio-sunxi.o devinput-rotary.o display.o display-menu.o i2c.o $(COD)
COBJS-TRON 		= mcp.o utils.o network.o console.o xmas.o flamingo.o sensors.o tasmota.o aqua.o ledstrip.o shutter.o curl.o wifi.o gpio-dummy.o button.o lcd.o i2c.o dac-alsa.o lib/frozen.o $(COD) $(COQ) $(COS)
COBJS-ODROID 	= mcp.o utils.o network.o console.o xmas.o flamingo.o sensors.o tasmota.o aqua.o ledstrip.o shutter.o curl.o wifi.o gpio-dummy.o lib/frozen.o $(COQ) $(COS)
COBJS-PICAM		= mcp.o utils.o network.o xmas.o flamingo.o sensors.o webcam.o gpio-bcm2835.o i2c.o i2c-sensors.o lib/frozen.o $(COQ)

all: $(OBJS)
	@echo "detected $(UNAME_M) architecture"
	@echo "To create executables specify target: \"make (anus|piwolf|sabre18|sabre28|tron|odroid|picam)\""

#
# mcp main programs  
#

anus: CFLAGS += -DMCP -DANUS
anus: clean $(COBJS-ANUS)
	$(CC) $(CFLAGS) -o mcp $(COBJS-ANUS) $(LIBS)

tron: CFLAGS += -DMCP -DTRON
tron: clean $(COBJS-TRON)
	$(CC) $(CFLAGS) -o mcp $(COBJS-TRON) $(LIBS) -lmodbus -lcurl

odroid: CFLAGS += -DMCP -DODROID
odroid: clean $(COBJS-ODROID) 
	$(CC) $(CFLAGS) -o mcp $(COBJS-ODROID) $(LIBS) -lmodbus -lcurl

picam: CFLAGS += -DMCP -DPICAM
picam: clean $(COBJS-PICAM)
	$(CC) $(CFLAGS) -o mcp $(COBJS-PICAM) $(LIBS)

piwolf: CFLAGS += -DMCP -DPIWOLF
piwolf: clean $(COBJS-PIWOLF)
	$(CC) $(CFLAGS) -o mcp $(COBJS-PIWOLF) $(LIBS)

sabre18: CFLAGS += -DMCP -DSABRE18
sabre18: clean $(COBJS-SABRE18)
	$(CC) $(CFLAGS) -o mcp $(COBJS-SABRE18) $(LIBS)

sabre28: CFLAGS += -DMCP -DSABRE28
sabre28: clean $(COBJS-SABRE28)
	$(CC) $(CFLAGS) -o mcp $(COBJS-SABRE28) $(LIBS) -lncurses -lmenu

#
# standalone executables
#

lcd: CFLAGS += -DMCP -DLCD -DSTDOUT -DDEBUG
lcd: clean $(COQ) mcp.o utils.o network.o lcd.o i2c.o lib/frozen.o
	$(CC) $(CFLAGS) -o lcd $(COQ) mcp.o utils.o network.o lcd.o i2c.o lib/frozen.o

tasmota: CFLAGS += -DMCP -DTASMOTA -DSTDOUT -DDEBUG
tasmota: clean $(COQ) mcp.o utils.o network.o tasmota.o flamingo.o gpio-dummy.o lib/frozen.o
	$(CC) $(CFLAGS) -o tasmota $(COQ) mcp.o utils.o network.o tasmota.o flamingo.o gpio-dummy.o lib/frozen.o

simulator: CFLAGS += -DMCP -DSIMULATOR -DRUN=\"/tmp\" -DSTATE=\"/tmp\" -DWORK=\"/tmp\" -DSTDOUT -DDEBUG
simulator: clean $(COQ) mcp.o utils.o network.o solar-simulator.o solar-collector.o solar-dispatcher.o mosmix.o sensors.o tasmota.o lib/frozen.o
	$(CC) $(CFLAGS) -o simulator $(COQ) mcp.o utils.o network.o solar-simulator.o solar-collector.o solar-dispatcher.o mosmix.o sensors.o tasmota.o lib/frozen.o -lm

solar: CFLAGS += -DSOLAR_MAIN -DRUN=\"/tmp\" -DSTATE=\"/tmp\" -DWORK=\"/tmp\" -DSTDOUT -DDEBUG
solar: clean $(COS) mcp.o utils.o network.o sensors.o curl.o lib/frozen.o
	$(CC) $(CFLAGS) -o solar $(COS) mcp.o utils.o network.o sensors.o curl.o lib/frozen.o -lmodbus -lm -lcurl

wifi: CFLAGS += -DWIFI_MAIN -DRUN=\"/tmp\" -DSTATE=\"/tmp\" -DSTDOUT -DDEBUG
wifi: clean mcp.o utils.o network.o console.o wifi.o
	$(CC) $(CFLAGS) -o wifi mcp.o utils.o network.o console.o wifi.o

flamingo: CFLAGS += -DFLAMINGO_MAIN -DSTDOUT
flamingo: clean mcp.o utils.o flamingo.o gpio-bcm2835.o
	$(CC) $(CFLAGS) -o flamingo mcp.o utils.o flamingo.o gpio-bcm2835.o

sensors-i2c: CFLAGS += -DMCP -DSTDOUT -DDEBUG
sensors-i2c: clean mcp.o utils.o i2c.o i2c-sensors.o
	$(CC) $(CFLAGS) -o sensors mcp.o utils.o i2c.o i2c-sensors.o

sensors-433: CFLAGS += -DMCP -DRUN=\"/tmp\" -DSTATE=\"/tmp\" -DSTDOUT -DDEBUG
sensors-433: clean $(COQ) mcp.o utils.o sensors.o network.o lib/frozen.o
	$(CC) $(CFLAGS) -o sensors $(COQ) mcp.o utils.o sensors.o network.o lib/frozen.o

gpio-sunxi: CFLAGS += -DGPIO_MAIN -DSTDOUT
gpio-sunxi: clean mcp.o utils.o gpio-sunxi.o
	$(CC) $(CFLAGS) -o gpio-sunxi mcp.o utils.o gpio-sunxi.o 

gpio-bcm2835: CFLAGS += -DGPIO_MAIN -DSTDOUT
gpio-bcm2835: clean mcp.o utils.o gpio-bcm2835.o
	$(CC) $(CFLAGS) -o gpio-bcm2835 mcp.o  utils.o gpio-bcm2835.o

display: CFLAGS += -DDISPLAY_MAIN -DSTDOUT
display: clean mcp.o utils.o display.o display-menu.o i2c.o dac-es9028.o gpio-sunxi.o
	$(CC) $(CFLAGS) -o display mcp.o utils.o display.o display-menu.o i2c.o dac-es9028.o gpio-sunxi.o -lncurses -lmenu -lm

switch: CFLAGS += -DSTDOUT
switch: clean mcp.o utils.o switch.o gpio-sunxi.o
	$(CC) $(CFLAGS) -o switch mcp.o utils.o switch.o gpio-sunxi.o

valgrind:
	valgrind --leak-check=full --show-leak-kinds=all --track-origins=yes --verbose --log-file=/tmp/valgrind-out.txt ./mcp
	
.PHONY: clean install install-local install-service keytable

clean:
	find . -type f -name '*.o' -delete
	rm -f mcp display switch sensors flamingo gpio-sunxi gpio-bcm2835 solar simulator sunspec mosmix template aqua ledstrip tasmota wifi lcd

install:
	@echo "[Installing and starting mcp]"
	systemctl stop mcp
	install -m 0755 mcp /usr/local/bin
	systemctl start mcp

install-service:
	@echo "[Installing systemd service unit]"
	mkdir -p /usr/local/lib/systemd/system/
	install -m 0644 misc/mcp.service /usr/local/lib/systemd/system/
	install -m 0644 -D misc/keymaps/* -t /etc/rc_keymaps
	install -m 0644 misc/90-devinput-infrared.rules /etc/udev/rules.d
	install -m 0644 misc/90-devinput-rotary.rules /etc/udev/rules.d
	systemctl daemon-reload
	systemctl enable mcp
	armbian-add-overlay misc/gpio-rotary.dts
	armbian-add-overlay misc/display-st7735r.dts

install-local:
	@echo "[Installing and starting local mcp]"
	killall -q mcp || true
	install -m 0755 mcp ~hje/bin
	~hje/bin/mcp

install-www:
	@echo "[Installing www pages]"
	cp -rv www/pv /server/www/
	cp -rv www/webcam /server/www/
	chown -R hje:hje /server/www/pv /server/www/webcam
	chown www-data:www-data /server/www/pv /server/www/webcam 
	chmod g+w /server/www/pv /server/www/webcam

keytable:
	@if [ ! -f /usr/include/linux/input-event-codes.h ]; then \
	  echo "Error you must set KERNEL_DIR to point to an extracted kernel source dir"; \
	  exit 1; \
	fi
	@echo generating keytable.h
	@printf "struct parse_event {\n\tchar *name;\n\tunsigned int value;\n};\n" > include/keytable.h

	@printf "struct parse_event events_type[] = {\n" >> include/keytable.h
	@more /usr/include/linux/input-event-codes.h | perl -n \
	-e 'if (m/^\#define\s+(EV_[^\s]+)\s+(0x[\d\w]+|[\d]+)/) ' \
	-e '{ printf "\t{\"%s\", %s},\n",$$1,$$2 if ($$1 ne "EV_VERSION"); }' \
	>> include/keytable.h
	@printf "\t{ NULL, 0}\n};\n" >> include/keytable.h

	@printf "struct parse_event msc_events[] = {\n" >> include/keytable.h
	@more /usr/include/linux/input-event-codes.h | perl -n \
	-e 'if (m/^\#define\s+(MSC_[^\s]+)\s+(0x[\d\w]+|[\d]+)/) ' \
	-e '{ printf "\t{\"%s\", %s},\n",$$1,$$2; }' \
	>> include/keytable.h
	@printf "\t{ NULL, 0}\n};\n" >> include/keytable.h

	@printf "struct parse_event key_events[] = {\n" >> include/keytable.h
	@more /usr/include/linux/input-event-codes.h | perl -n \
	-e 'if (m/^\#define\s+(KEY_[^\s]+)\s+(0x[\d\w]+|[\d]+)/) ' \
	-e '{ printf "\t{\"%s\", %s},\n",$$1,$$2; }' \
	-e 'if (m/^\#define\s+(BTN_[^\s]+)\s+(0x[\d\w]+|[\d]+)/) ' \
	-e '{ printf "\t{\"%s\", %s},\n",$$1,$$2; }' \
	>> include/keytable.h
	@printf "\t{ NULL, 0}\n};\n" >> include/keytable.h

	@printf "struct parse_event rel_events[] = {\n" >> include/keytable.h
	@more /usr/include/linux/input-event-codes.h | perl -n \
	-e 'if (m/^\#define\s+(REL_[^\s]+)\s+(0x[\d\w]+|[\d]+)/) ' \
	-e '{ printf "\t{\"%s\", %s},\n",$$1,$$2; }' \
	>> include/keytable.h
	@printf "\t{ NULL, 0}\n};\n" >> include/keytable.h

	@printf "struct parse_event abs_events[] = {\n" >> include/keytable.h
	@more /usr/include/linux/input-event-codes.h | perl -n \
	-e 'if (m/^\#define\s+(ABS_[^\s]+)\s+(0x[\d\w]+|[\d]+)/) ' \
	-e '{ printf "\t{\"%s\", %s},\n",$$1,$$2; }' \
	>> include/keytable.h
	@printf "\t{ NULL, 0}\n};\n" >> include/keytable.h
