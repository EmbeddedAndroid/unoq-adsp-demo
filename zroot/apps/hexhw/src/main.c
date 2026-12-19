/*
 * Hardware smoke test for Zephyr as an H2 guest on a Qualcomm DSP:
 * prints the fingerprint and the timer rate, then proves the timer
 * interrupt works with a heartbeat that sleeps in 500 ms steps.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <ramlog.h>

static struct zhex_ramlog *const rl = (struct zhex_ramlog *)CONFIG_ZHEX_RAMLOG_ADDR;

int main(void)
{
	uint64_t c0 = k_cycle_get_64();

	printk("Hello World! %s\n", CONFIG_BOARD_TARGET);
	printk("zhex fingerprint %s\n", CONFIG_ZHEX_FINGERPRINT);
	printk("zhex hw cycles/s %u ticks/s %u\n", sys_clock_hw_cycles_per_sec(),
	       CONFIG_SYS_CLOCK_TICKS_PER_SEC);

	for (uint32_t i = 1;; i++) {
		k_msleep(500);
		rl->heartbeat = i;
		rl->uptime_ms = k_uptime_get_32();
		if (i <= 4 || (i % 20) == 0) {
			printk("zhex heartbeat %u uptime %u ms cycles %llu\n", i,
			       rl->uptime_ms, k_cycle_get_64() - c0);
		} else {
			zhex_ramlog_sync();
		}
	}
	return 0;
}
