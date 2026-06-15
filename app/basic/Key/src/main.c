/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Key sample:
 *   - Press key2 (sw2): red led (led0) blinks, green led (led1) turns off.
 *   - Press key1 (sw1): green led (led1) blinks, red led (led0) turns off.
 *   - Press key0 (sw0): stop blinking, both leds turn off.
 * Each key press is also reported over usart1 (console).
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>

/* Blink interval: 500 ms */
#define BLINK_INTERVAL_MS 500

/* Debounce window: ignore repeated key edges within this time (ms) */
#define DEBOUNCE_MS 50

/* led0 -> red_led (gpiob 1), led1 -> green_led (gpiob 0) */
#define LED_RED_NODE   DT_ALIAS(led0)
#define LED_GREEN_NODE DT_ALIAS(led1)

/* sw0 -> user_button0 (key0), sw1 -> user_button1 (key1), sw2 -> user_button2 (key2) */
#define KEY0_NODE DT_ALIAS(sw0)
#define KEY1_NODE DT_ALIAS(sw1)
#define KEY2_NODE DT_ALIAS(sw2)

static const struct gpio_dt_spec led_red = GPIO_DT_SPEC_GET(LED_RED_NODE, gpios);
static const struct gpio_dt_spec led_green = GPIO_DT_SPEC_GET(LED_GREEN_NODE, gpios);
static const struct gpio_dt_spec key0 = GPIO_DT_SPEC_GET(KEY0_NODE, gpios);
static const struct gpio_dt_spec key1 = GPIO_DT_SPEC_GET(KEY1_NODE, gpios);
static const struct gpio_dt_spec key2 = GPIO_DT_SPEC_GET(KEY2_NODE, gpios);

/* Active blink mode, updated from the key interrupt callbacks */
enum blink_mode {
	MODE_NONE = 0,
	MODE_RED,
	MODE_GREEN,
};

static volatile enum blink_mode mode = MODE_NONE;

static struct gpio_callback key0_cb_data;
static struct gpio_callback key1_cb_data;
static struct gpio_callback key2_cb_data;

/* Time of the last accepted edge per key, used for software debounce */
static uint32_t key0_last_ms;
static uint32_t key1_last_ms;
static uint32_t key2_last_ms;

static void key0_pressed(const struct device *dev, struct gpio_callback *cb,
			 uint32_t pins)
{
	uint32_t now = k_uptime_get_32();

	/* Drop the contact-bounce burst that follows a real press */
	if (now - key0_last_ms < DEBOUNCE_MS) {
		return;
	}
	key0_last_ms = now;

	/* Keep the ISR short: only record intent, print/blink in main() */
	mode = MODE_NONE;
}

static void key1_pressed(const struct device *dev, struct gpio_callback *cb,
			 uint32_t pins)
{
	uint32_t now = k_uptime_get_32();

	if (now - key1_last_ms < DEBOUNCE_MS) {
		return;
	}
	key1_last_ms = now;

	mode = MODE_GREEN;
}

static void key2_pressed(const struct device *dev, struct gpio_callback *cb,
			 uint32_t pins)
{
	uint32_t now = k_uptime_get_32();

	if (now - key2_last_ms < DEBOUNCE_MS) {
		return;
	}
	key2_last_ms = now;

	mode = MODE_RED;
}

static int setup_led(const struct gpio_dt_spec *led)
{
	if (!gpio_is_ready_dt(led)) {
		printk("Error: LED device %s is not ready\n", led->port->name);
		return -ENODEV;
	}

	return gpio_pin_configure_dt(led, GPIO_OUTPUT_INACTIVE);
}

static int setup_key(const struct gpio_dt_spec *key, struct gpio_callback *cb,
		     gpio_callback_handler_t handler)
{
	int ret;

	if (!gpio_is_ready_dt(key)) {
		printk("Error: key device %s is not ready\n", key->port->name);
		return -ENODEV;
	}

	ret = gpio_pin_configure_dt(key, GPIO_INPUT | GPIO_PULL_UP);
	if (ret < 0) {
		printk("Error %d: failed to configure key pin\n", ret);
		return ret;
	}

	ret = gpio_pin_interrupt_configure_dt(key, GPIO_INT_EDGE_TO_ACTIVE);
	if (ret < 0) {
		printk("Error %d: failed to configure key interrupt\n", ret);
		return ret;
	}

	gpio_init_callback(cb, handler, BIT(key->pin));
	gpio_add_callback(key->port, cb);

	return 0;
}

int main(void)
{
	if (setup_led(&led_red) < 0 || setup_led(&led_green) < 0) {
		return 0;
	}

	if (setup_key(&key0, &key0_cb_data, key0_pressed) < 0 ||
	    setup_key(&key1, &key1_cb_data, key1_pressed) < 0 ||
	    setup_key(&key2, &key2_cb_data, key2_pressed) < 0) {
		return 0;
	}

	printk("Key sample started: KEY2 (red), KEY1 (green), KEY0 (stop)\n");

	enum blink_mode current;
	enum blink_mode previous = MODE_NONE;

	while (1) {
		/* Sample the volatile state once per iteration */
		current = mode;

		/* Report only when the mode actually changes: one line per press */
		if (current != previous) {
			switch (current) {
			case MODE_RED:
				printk("KEY2 pressed -> RED led blinking, GREEN led off\n");
				break;
			case MODE_GREEN:
				printk("KEY1 pressed -> GREEN led blinking, RED led off\n");
				break;
			default:
				printk("KEY0 pressed -> blinking stopped, both leds off\n");
				break;
			}
			previous = current;
		}

		switch (current) {
		case MODE_RED:
			gpio_pin_set_dt(&led_green, 0);
			gpio_pin_toggle_dt(&led_red);
			break;
		case MODE_GREEN:
			gpio_pin_set_dt(&led_red, 0);
			gpio_pin_toggle_dt(&led_green);
			break;
		default:
			/* No key pressed yet: keep both off */
			gpio_pin_set_dt(&led_red, 0);
			gpio_pin_set_dt(&led_green, 0);
			break;
		}

		k_msleep(BLINK_INTERVAL_MS);
	}

	return 0;
}
