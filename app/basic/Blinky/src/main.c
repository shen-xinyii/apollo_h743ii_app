/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Toggle led0 every 1s and print the current LED state over usart1 (console).
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>

/* Blink interval: 1000 ms */
#define BLINK_INTERVAL_MS 1000

/* The led0 alias maps to red_led (gpiob 1) in the devicetree */
#define LED0_NODE DT_ALIAS(led0)

static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(LED0_NODE, gpios);

int main(void)
{
	int ret;

	if (!gpio_is_ready_dt(&led)) {
		printk("Error: LED device %s is not ready\n", led.port->name);
		return 0;
	}

	/* Configure as output, initial state off */
	ret = gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE);
	if (ret < 0) {
		printk("Error %d: failed to configure LED pin\n", ret);
		return 0;
	}

	printk("Blinky started: toggling led0 every %d ms\n", BLINK_INTERVAL_MS);

	while (1) {
		ret = gpio_pin_toggle_dt(&led);
		if (ret < 0) {
			printk("Error %d: failed to toggle LED\n", ret);
			return 0;
		}

		/* Read the logical level after toggling: 1 = ON, 0 = OFF */
		int state = gpio_pin_get_dt(&led);

		printk("LED0 state: %s\n", state ? "ON" : "OFF");

		k_msleep(BLINK_INTERVAL_MS);
	}

	return 0;
}
