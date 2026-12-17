// gcc -Wall -DSTDOUT -I./include -o switch switch.c gpio-sunxi.c mcp.c utils.c network.c

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

#include "utils.h"
#include "gpio.h"
#include "mcp.h"

#define GPIO_DAC_POWER		"PG11"
#define GPIO_DAC_MCLK		"PA6"

// deprecated - use MCP telnet console

int main(int argc, char **argv) {
	xlog("SWITCH initializing");
	mcp_init();

	int power = gpio_configure(GPIO_DAC_POWER, 1, 0, -1);
	xlog("DAC power is %s", power ? "ON" : "OFF");

	gpio_configure(GPIO_DAC_MCLK, 3, 0, -1);
	gpio_print(GPIO_DAC_MCLK);
	gpio_set(GPIO_DAC_POWER, !power);
}
