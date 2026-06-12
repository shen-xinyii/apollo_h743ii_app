/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Interrupt-driven UART echo on usart1.
 *
 * Every character received over usart1 is immediately sent back out over the
 * same UART using the interrupt-driven TX path (per-character echo), without
 * waiting for a line terminator.
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>

/* Use the board console UART (usart1, see board devicetree) */
#define UART_NODE DT_CHOSEN(zephyr_console)

/* Message queue holding single received bytes to be echoed by the main loop */
K_MSGQ_DEFINE(uart_msgq, 1, 64, 1);

static const struct device *const uart_dev = DEVICE_DT_GET(UART_NODE);

/* TX state, consumed by the ISR while sending */
static const char *tx_buf;
static int tx_len;
static int tx_pos;

/*
 * Interrupt service routine: handles both RX (assemble a line) and
 * TX (drain the pending buffer).
 */
static void uart_isr(const struct device *dev, void *user_data)
{
	ARG_UNUSED(user_data);

	if (!uart_irq_update(dev)) {
		return;
	}

	/* RX: hand every received byte straight to the main loop */
	while (uart_irq_rx_ready(dev)) {
		uint8_t c;

		if (uart_fifo_read(dev, &c, 1) != 1) {
			continue;
		}

		k_msgq_put(&uart_msgq, &c, K_NO_WAIT);
	}

	/* TX: feed remaining bytes of the current message into the FIFO */
	if (uart_irq_tx_ready(dev) && tx_buf != NULL) {
		if (tx_pos < tx_len) {
			tx_pos += uart_fifo_fill(dev,
						 (const uint8_t *)&tx_buf[tx_pos],
						 tx_len - tx_pos);
		}

		if (tx_pos >= tx_len) {
			/* All sent: stop TX interrupts */
			uart_irq_tx_disable(dev);
			tx_buf = NULL;
		}
	}
}

/* Send a string out the UART using the interrupt-driven TX path */
static void uart_send(const char *s, int len)
{
	tx_buf = s;
	tx_len = len;
	tx_pos = 0;

	uart_irq_tx_enable(uart_dev);

	/* Wait until the ISR has flushed the whole message */
	while (tx_buf != NULL) {
		k_msleep(1);
	}
}

int main(void)
{
	char c;

	if (!device_is_ready(uart_dev)) {
		printk("UART device not ready\n");
		return 0;
	}

	uart_irq_callback_user_data_set(uart_dev, uart_isr, NULL);
	uart_irq_rx_enable(uart_dev);

	printk("UART interrupt echo ready. Every character is echoed back.\n");

	/* Echo each received character back over the UART immediately */
	while (k_msgq_get(&uart_msgq, &c, K_FOREVER) == 0) {
		uart_send(&c, 1);
	}

	return 0;
}
