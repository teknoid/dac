UNAME_M := $(shell uname -m)

CFLAGS = -Iinclude -Wall
#CFLAGS = -Iinclude -Wall -std=gnu99 -ggdb3 -Og

SRCS := $(shell find . -maxdepth 2 -name '*.c' | sort)
OBJS := $(patsubst %.c, %.o, $(SRCS))

# object collections for MCP, DAC, MQTT and SOLAR
COM		= mcp.o utils.o network.o
COD		= mpd.o replaygain.o lib/mp3gain-id3.o lib/mp3gain-ape.o
COQ		= mqtt-rx.o mqtt-tx.o lib/mqtt.o lib/mqtt_pal.o
COS		= solar-collector.o solar-dispatcher.o mosmix.o solar-modbus.o sunspec.o
#COS	= solar-collector.o solar-dispatcher.o mosmix.o solar-api.o

COBJS-ANUS 		= dac-alsa.o $(COM) $(COD) 
COBJS-PIWOLF 	= sysmon.o dac-piwolf.o tasmota.o devinput-infrared.o gpio-bcm2835.o lib/frozen.o $(COM) $(COD) $(COQ)
COBJS-SABRE18	= sysmon.o dac-es9018.o tasmota.o devinput-infrared.o gpio-sunxi.o lib/frozen.o $(COM) $(COD) $(COQ)
COBJS-SABRE28	= sysmon.o dac-es9028.o tasmota.o devinput-infrared.o gpio-sunxi.o devinput-rotary.o display.o display-menu.o i2c.o lib/frozen.o $(COM) $(COD) $(COQ)
COBJS-TRON 		= sysmon.o xmas.o flamingo.o sensors.o tasmota.o aqua.o ledstrip.o shutter.o curl.o wifi.o gpio-dummy.o dac-alsa.o lib/frozen.o $(COM) $(COD) $(COQ) $(COS)
COBJS-ODROID 	= sysmon.o xmas.o flamingo.o sensors.o tasmota.o aqua.o ledstrip.o shutter.o curl.o wifi.o gpio-dummy.o lib/frozen.o $(COM) $(COQ) $(COS)
COBJS-PICAM		= sysmon.o xmas.o flamingo.o sensors.o webcam.o gpio-bcm2835.o i2c.o i2c-sensors.o lib/frozen.o $(COM) $(COQ)
COBJS-SYSMON	= sysmon.o mqtt-tx.o lib/mqtt.o lib/mqtt_pal.o lib/frozen.o $(COM)

all: $(OBJS)
	@echo "detected $(UNAME_M) architecture"
	@echo "To create executables specify target: \"make (anus|piwolf|sabre18|sabre28|tron|odroid|picam)\""

#
# mcp main programs  
#

anus: CFLAGS += -DMCP -DANUS
anus: clean $(COBJS-ANUS)
	$(CC) $(CFLAGS) -o mcp $(COBJS-ANUS) -lmpdclient -lFLAC -lid3tag -lmagic -lm

piwolf: CFLAGS += -DMCP -DPIWOLF
piwolf: clean $(COBJS-PIWOLF)
	$(CC) $(CFLAGS) -o mcp $(COBJS-PIWOLF) -lmpdclient -lFLAC -lid3tag -lmagic -lm

sabre18: CFLAGS += -DMCP -DSABRE18
sabre18: clean $(COBJS-SABRE18)
	$(CC) $(CFLAGS) -o mcp $(COBJS-SABRE18) -lmpdclient -lFLAC -lid3tag -lmagic -lm

sabre28: CFLAGS += -DMCP -DSABRE28
sabre28: clean $(COBJS-SABRE28)
	$(CC) $(CFLAGS) -o mcp $(COBJS-SABRE28) -lmpdclient -lFLAC -lid3tag -lmagic -lm -lncurses -lmenu

tron: CFLAGS += -DMCP -DTRON
tron: clean $(COBJS-TRON)
	$(CC) $(CFLAGS) -o mcp $(COBJS-TRON) -lmpdclient -lFLAC -lid3tag -lmagic -lm -lmodbus -lcurl

odroid: CFLAGS += -DMCP -DODROID
odroid: clean $(COBJS-ODROID) 
	$(CC) $(CFLAGS) -o mcp $(COBJS-ODROID) -lmodbus -lcurl -lm

picam: CFLAGS += -DMCP -DPICAM
picam: clean $(COBJS-PICAM)
	$(CC) $(CFLAGS) -o mcp $(COBJS-PICAM)

sysmon: CFLAGS += -DMCP
sysmon: clean $(COBJS-SYSMON)
	$(CC) $(CFLAGS) -o mcp $(COBJS-SYSMON)




#
# standalone executables
#


tasmota: CFLAGS += -DMCP -DTASMOTA -DSTDOUT -DDEBUG
tasmota: clean tasmota.o flamingo.o gpio-dummy.o lib/frozen.o $(COM) $(COQ)
	$(CC) $(CFLAGS) -o tasmota tasmota.o flamingo.o gpio-dummy.o lib/frozen.o $(COM) $(COQ)

simulator: CFLAGS += -DMCP -DSIMULATOR -DRUN=\"/tmp\" -DSTATE=\"/tmp\" -DWORK=\"/tmp\" -DSTDOUT -DDEBUG
simulator: clean solar-simulator.o solar-collector.o solar-dispatcher.o mosmix.o sensors.o tasmota.o flamingo.o gpio-dummy.o lib/frozen.o $(COM) $(COQ)
	$(CC) $(CFLAGS) -o simulator solar-simulator.o solar-collector.o solar-dispatcher.o mosmix.o sensors.o tasmota.o flamingo.o gpio-dummy.o lib/frozen.o $(COM) $(COQ) -lm

solar: CFLAGS += -DSOLAR_MAIN -DRUN=\"/tmp\" -DSTATE=\"/tmp\" -DWORK=\"/tmp\" -DSTDOUT -DDEBUG
solar: clean sensors.o curl.o lib/frozen.o $(COM) $(COS)
	$(CC) $(CFLAGS) -o solar sensors.o curl.o lib/frozen.o $(COM) $(COS) -lmodbus -lm -lcurl

wifi: CFLAGS += -DWIFI_MAIN -DRUN=\"/tmp\" -DSTATE=\"/tmp\" -DSTDOUT -DDEBUG
wifi: clean wifi.o $(COM)
	$(CC) $(CFLAGS) -o wifi wifi.o $(COM)

flamingo: CFLAGS += -DFLAMINGO_MAIN -DSTDOUT
flamingo: clean flamingo.o gpio-bcm2835.o $(COM)
	$(CC) $(CFLAGS) -o flamingo flamingo.o gpio-bcm2835.o $(COM)

i2c-lcd: CFLAGS += -DMCP -DI2C_LCD -DSTDOUT -DDEBUG
i2c-lcd: clean i2c-lcd.o i2c.o lib/frozen.o $(COM) $(COQ)
	$(CC) $(CFLAGS) -o lcd i2c-lcd.o i2c.o lib/frozen.o $(COM) $(COQ)

i2c-sensors: CFLAGS += -DMCP -DSTDOUT -DDEBUG
i2c-sensors: clean i2c.o i2c-sensors.o $(COM)
	$(CC) $(CFLAGS) -o sensors i2c.o i2c-sensors.o $(COM)

sensors: CFLAGS += -DMCP -DRUN=\"/tmp\" -DSTATE=\"/tmp\" -DSTDOUT -DDEBUG
sensors: clean sensors.o lib/frozen.o $(COM) $(COQ)
	$(CC) $(CFLAGS) -o sensors sensors.o lib/frozen.o $(COM) $(COQ)

gpio-sunxi: CFLAGS += -DGPIO_MAIN -DSTDOUT
gpio-sunxi: clean gpio-sunxi.o $(COM)
	$(CC) $(CFLAGS) -o gpio-sunxi gpio-sunxi.o $(COM) 

gpio-bcm2835: CFLAGS += -DGPIO_MAIN -DSTDOUT
gpio-bcm2835: clean gpio-bcm2835.o $(COM)
	$(CC) $(CFLAGS) -o gpio-bcm2835 gpio-bcm2835.o $(COM)

display: CFLAGS += -DDISPLAY_MAIN -DSTDOUT
display: clean display.o display-menu.o i2c.o dac-es9028.o gpio-sunxi.o $(COM)
	$(CC) $(CFLAGS) -o display display.o display-menu.o i2c.o dac-es9028.o gpio-sunxi.o $(COM) -lncurses -lmenu -lm

devinput: CFLAGS += -DMCP -DSTDOUT -DDEBUG
devinput: clean devinput-infrared.o devinput-rotary.o $(COM)
	$(CC) $(CFLAGS) -o devinput devinput-infrared.o devinput-rotary.o $(COM)

switch: CFLAGS += -DSTDOUT
switch: clean switch.o gpio-sunxi.o $(COM)
	$(CC) $(CFLAGS) -o switch switch.o gpio-sunxi.o $(COM)

valgrind:
	valgrind --leak-check=full --show-leak-kinds=all --track-origins=yes --verbose --log-file=/tmp/valgrind-out.txt ./mcp
	
.PHONY: clean install install-local install-service keytable

clean:
	find . -type f -name '*.o' -delete
	rm -f mcp display switch devinput sensors flamingo gpio-sunxi gpio-bcm2835 solar simulator sunspec mosmix template aqua ledstrip tasmota wifi lcd sysmon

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
