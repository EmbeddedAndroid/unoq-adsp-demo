/*
 * "clk" and "bench" shell commands: read or set the QDSP6 core clock and
 * time the shared workloads (shared/bench) with the scheduler locked, so
 * the frame loop does not run in between. "hwinfo" prints what H2 read
 * from the core's configuration table, HVX included.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <stdlib.h>
#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>

#include <hexagon_vm.h>
#include <q6clk.h>
#include "zhex_bench.h"

static const char *const labels[] = { "idle", "snake", "updown", "wave" };

/* a whole unsigned number that fits in 32 bits, else -1 */
static int64_t arg_u32(const char *s, int base)
{
	char *end;
	unsigned long long v = strtoull(s, &end, base);

	return *s == '\0' || *s == '-' || *end != '\0' || v > UINT32_MAX ? -1 : (int64_t)v;
}

static int cmd_clk(const struct shell *sh, size_t argc, char **argv)
{
	struct q6clk_regs r;

	if (argc > 1) {
		int64_t khz = arg_u32(argv[1], 10);
		int64_t src = argc > 2 ? arg_u32(argv[2], 10) : CONFIG_ZHEX_Q6_PLL_SRC;
		int64_t outputs = argc > 3 ? arg_u32(argv[3], 0) : Q6CLK_OUTPUTS;
		int ret;

		if (khz < 0 || src < 0 || outputs < 0) {
			shell_error(sh, "clk: expected numbers: kHz [src [outputs]]");
			return -EINVAL;
		}
		ret = q6clk_set_khz((uint32_t)khz, (uint32_t)src, (uint32_t)outputs);
		if (ret < 0) {
			shell_error(sh, "clk: set %u kHz from source %u failed (%d)", (uint32_t)khz,
				    (uint32_t)src, ret);
		}
	}
	q6clk_read(&r);
	shell_print(sh, "clk: core %u kHz (UPCYCLE over 100 ms of the %u Hz timer)",
		    q6clk_measure_khz(100), sys_clock_hw_cycles_per_sec());
	shell_print(sh, "clk: rcg cmd %08x cfg %08x cbcr %08x", r.cmd_rcgr, r.cfg_rcgr,
		    r.core_cbcr);
	shell_print(sh, "clk: pll mode %08x l %08x user %08x user_u %08x config %08x status %08x",
		    r.pll_mode, r.pll_l, r.pll_user, r.pll_user_u, r.pll_config, r.pll_status);
	shell_print(sh, "clk: last start: bypass %08x reset %08x/%08x end %08x/%08x lock %d",
		    r.last.mode_bypass, r.last.mode_reset, r.last.status_reset, r.last.mode_end,
		    r.last.status_end, r.last.lock_cyc);
	return 0;
}

static int cmd_bench(const struct shell *sh, size_t argc, char **argv)
{
	int64_t runs = argc > 1 ? arg_u32(argv[1], 10) : 10;
	uint32_t n = (uint32_t)runs;
	uint64_t m_sum = 0, e_sum = 0, m_min = UINT64_MAX, e_min = UINT64_MAX;
#ifdef ZHEX_BENCH_MOJO
	uint64_t j_sum = 0, j_min = UINT64_MAX;
	uint32_t j_iters = 0;
#endif
	uint32_t iters = 0, score = 0, khz;
	int top = 0;

	/* the scheduler stays locked: 100 runs take 10 s at 19.2 MHz */
	if (runs < 1 || runs > 100) {
		shell_error(sh, "bench: expected 1..100 runs");
		return -EINVAL;
	}
	khz = q6clk_measure_khz(100);
	k_sched_lock();
	for (uint32_t i = 0; i < n; i++) {
		uint64_t t0 = k_cycle_get_64(), d;

		iters = zhex_bench_mandel();
		d = k_cycle_get_64() - t0;
		m_sum += d;
		m_min = MIN(m_min, d);
	}
	for (uint32_t i = 0; i < n; i++) {
		uint64_t t0 = k_cycle_get_64(), d;

		top = zhex_bench_ei(&score);
		d = k_cycle_get_64() - t0;
		e_sum += d;
		e_min = MIN(e_min, d);
	}
#ifdef ZHEX_BENCH_MOJO
	for (uint32_t i = 0; i < n; i++) {
		uint64_t t0 = k_cycle_get_64(), d;

		j_iters = zhex_bench_mandel_mojo();
		d = k_cycle_get_64() - t0;
		j_sum += d;
		j_min = MIN(j_min, d);
	}
#endif
	k_sched_unlock();
	shell_print(sh, "bench: adsp core %u kHz, %u runs each", khz, n);
	shell_print(sh, "bench: mandel %llu us/frame (min %llu), %u iterations",
		    k_cyc_to_us_floor64(m_sum / n), k_cyc_to_us_floor64(m_min), iters);
	shell_print(sh, "bench: ei %llu us/inference (min %llu), top %s %u.%03u",
		    k_cyc_to_us_floor64(e_sum / n), k_cyc_to_us_floor64(e_min),
		    top >= 0 && top < 4 ? labels[top] : "error", score / 1000, score % 1000);
#ifdef ZHEX_BENCH_MOJO
	shell_print(sh, "bench: mandel-mojo %llu us/frame (min %llu), %u iterations",
		    k_cyc_to_us_floor64(j_sum / n), k_cyc_to_us_floor64(j_min), j_iters);
#endif
	return 0;
}

static int cmd_hwinfo(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	shell_print(sh, "hwinfo: rev %08x syscfg %08x cfgbase %08x boot_flags %08x",
		    hexagon_vm_getinfo(vm_info_rev), hexagon_vm_getinfo(vm_info_syscfg),
		    hexagon_vm_getinfo(vm_info_cfgbase), hexagon_vm_getinfo(vm_info_boot_flags));
	shell_print(sh, "hwinfo: hvx contexts %u vlength %u switch %u",
		    hexagon_vm_getinfo(vm_info_hvx_contexts),
		    hexagon_vm_getinfo(vm_info_hvx_vlength),
		    hexagon_vm_getinfo(vm_info_hvx_switch));
	shell_print(sh, "hwinfo: l2mem %u tcm base %08x size %u hthreads %08x",
		    hexagon_vm_getinfo(vm_info_l2mem_size), hexagon_vm_getinfo(vm_info_tcm_base),
		    hexagon_vm_getinfo(vm_info_tcm_size), hexagon_vm_getinfo(vm_info_hthreads));
	return 0;
}

SHELL_CMD_ARG_REGISTER(clk, NULL, "[kHz [src [outputs]]] show or set the QDSP6 core clock (19200, 403200, 595200, 729600, 864000, 921600, 998400)", cmd_clk, 1, 3);
SHELL_CMD_ARG_REGISTER(bench, NULL, "[runs] time the Mandelbrot frame and EI inference",
		       cmd_bench, 1, 1);
SHELL_CMD_ARG_REGISTER(hwinfo, NULL, "core revision, configuration and HVX units as H2 reads them",
		       cmd_hwinfo, 1, 0);
