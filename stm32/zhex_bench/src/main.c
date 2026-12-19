/*
 * STM32 side of the ADSP comparison: time the shared workloads
 * (shared/bench) the way the ADSP "bench" command does and print the same
 * lines on the console every 10 s.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "fp.h"
#include "zhex_bench.h"

#define RUNS 10

extern uint32_t SystemCoreClock;

static const char *const labels[] = { "idle", "snake", "updown", "wave" };

int main(void)
{
	printk("zhex bench: stm32 %s, core %u Hz, timer %u Hz\n", ZHEX_BENCH_FP,
	       SystemCoreClock, sys_clock_hw_cycles_per_sec());
	for (;;) {
		uint64_t m_sum = 0, e_sum = 0, m_min = UINT64_MAX, e_min = UINT64_MAX;
		uint32_t iters = 0, score = 0;
		int top = 0;

		for (int i = 0; i < RUNS; i++) {
			uint64_t t0 = k_cycle_get_64(), d;

			iters = zhex_bench_mandel();
			d = k_cycle_get_64() - t0;
			m_sum += d;
			m_min = MIN(m_min, d);
		}
		for (int i = 0; i < RUNS; i++) {
			uint64_t t0 = k_cycle_get_64(), d;

			top = zhex_bench_ei(&score);
			d = k_cycle_get_64() - t0;
			e_sum += d;
			e_min = MIN(e_min, d);
		}
		printk("bench: stm32 core %u kHz, %d runs each\n", SystemCoreClock / 1000U, RUNS);
		printk("bench: mandel %llu us/frame (min %llu), %u iterations\n",
		       k_cyc_to_us_floor64(m_sum / RUNS), k_cyc_to_us_floor64(m_min), iters);
		printk("bench: ei %llu us/inference (min %llu), top %s %u.%03u\n",
		       k_cyc_to_us_floor64(e_sum / RUNS), k_cyc_to_us_floor64(e_min),
		       top >= 0 && top < 4 ? labels[top] : "error", score / 1000, score % 1000);
		k_msleep(10000);
	}
	return 0;
}
