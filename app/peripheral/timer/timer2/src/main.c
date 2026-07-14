/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Run every general-purpose timer on the STM32H743 concurrently, in rounds.
 *
 * Output is organised in "rounds": each round arms timer1, timer2, ... timer17
 * all at the same instant. timerN counts for N seconds before it fires exactly
 * once and prints "hello,world,from timerN!" (timer1 -> 1 s, ... timer17 ->
 * 17 s). Because the timers run in parallel, timer1 prints at 1 s, timer2 at
 * 2 s, ... timer17 at 17 s within the same round. Once timer17 has fired the
 * round waits 1 s and then re-arms every timer again, and so on.
 *
 * The console output is still strictly ordered (timer1..timer17) because the
 * firing times are 1 s apart, even though all timers are active at once.
 *
 * Implementation notes:
 *   - Each timer uses the counter's periodic top-value callback (the UPDATE /
 *     auto-reload event). This also works on the basic timers TIM6/TIM7, which
 *     have no capture/compare channels and so cannot use counter alarms.
 *   - The callback stops its own timer so it fires only once per round, then
 *     posts its timer number to a message queue. The main thread drains the
 *     queue and does the printing, keeping the ISR work minimal.
 *   - The period in ticks is computed from the driver's real frequency via
 *     counter_us_to_ticks(), so it stays correct regardless of the timer clock
 *     and fits inside the 0xFFFF range of the 16-bit timers even for 17 s.
 *   - TIM9/TIM10/TIM11 do not exist on the STM32H743, so they are absent.
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/counter.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

/* Fetch the "counter" child device of a "timersN" node label. */
#define TIMER_COUNTER(label) DEVICE_DT_GET(DT_CHILD(DT_NODELABEL(label), counter))

struct timer_ctx {
	const struct device *dev;
	uint8_t num;   /* timer number, which is also its interval in seconds */
};

static struct timer_ctx timers[] = {
	{ TIMER_COUNTER(timers1),   1 },
	{ TIMER_COUNTER(timers2),   2 },
	{ TIMER_COUNTER(timers3),   3 },
	{ TIMER_COUNTER(timers4),   4 },
	{ TIMER_COUNTER(timers5),   5 },
	{ TIMER_COUNTER(timers6),   6 },
	{ TIMER_COUNTER(timers7),   7 },
	{ TIMER_COUNTER(timers8),   8 },
	{ TIMER_COUNTER(timers12), 12 },
	{ TIMER_COUNTER(timers13), 13 },
	{ TIMER_COUNTER(timers14), 14 },
	{ TIMER_COUNTER(timers15), 15 },
	{ TIMER_COUNTER(timers16), 16 },
	{ TIMER_COUNTER(timers17), 17 },
};

/* Each fired timer posts its number here; the main thread drains and prints. */
K_MSGQ_DEFINE(fired_q, sizeof(uint8_t), ARRAY_SIZE(timers), 1);

static void timer_top_cb(const struct device *dev, void *user_data)
{
	struct timer_ctx *t = user_data;

	/* Stop immediately so this timer fires only once per round, then hand
	 * its number to the main thread for printing.
	 */
	counter_stop(dev);
	(void)k_msgq_put(&fired_q, &t->num, K_NO_WAIT);
}

/* Arm a single timer to count for t->num seconds and fire once. */
static int arm_timer(struct timer_ctx *t)
{
	struct counter_top_cfg top_cfg = {
		.ticks = counter_us_to_ticks(t->dev, (uint64_t)t->num * 1000000U),
		.callback = timer_top_cb,
		.user_data = t,
		.flags = 0,   /* reset the counter to 0 on (re)arm */
	};
	int err;

	err = counter_set_top_value(t->dev, &top_cfg);
	if (err) {
		printk("timer%u: set_top_value failed (%d) "
		       "[top=%u ticks, freq=%u Hz]\n",
		       t->num, err, top_cfg.ticks,
		       counter_get_frequency(t->dev));
		return err;
	}

	return counter_start(t->dev);
}

int main(void)
{
	uint32_t round = 0;

	printk("Concurrent timer demo: one round arms timer1..timer17 at once, "
	       "each firing once at its own second (TIM9/10/11 absent on H743)\n");

	while (1) {
		unsigned int armed = 0;

		printk("\n===== round %u =====\n", ++round);

		/* Drop any stale messages from a previous round, just in case. */
		k_msgq_purge(&fired_q);

		/* Arm every timer at the same instant so they run in parallel. */
		for (size_t i = 0; i < ARRAY_SIZE(timers); i++) {
			struct timer_ctx *t = &timers[i];

			if (!device_is_ready(t->dev)) {
				printk("timer%u: counter device not ready, "
				       "skipping\n", t->num);
				continue;
			}

			if (arm_timer(t) != 0) {
				printk("timer%u: start failed, skipping\n",
				       t->num);
				continue;
			}

			armed++;
		}

		/* Print each timer as it fires; they arrive in order timer1..17
		 * because their firing times are 1 s apart.
		 */
		for (unsigned int i = 0; i < armed; i++) {
			uint8_t num;

			k_msgq_get(&fired_q, &num, K_FOREVER);
			printk("hello,world,from timer%u!\n", num);
		}

		/* Wait 1 s after the last timer before starting the next round. */
		k_sleep(K_SECONDS(1));
	}

	return 0;
}
