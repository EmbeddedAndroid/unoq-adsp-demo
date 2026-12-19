/*
 * QDSP6 core clock on the Agatti ADSP: the Q6 core runs from the 19.2 MHz
 * XO at reset and nothing else raises it, so the guest programs the
 * QDSP6SS Spark PLL and switches the core RCG to it.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef ZHEX_Q6CLK_H_
#define ZHEX_Q6CLK_H_

#include <stdint.h>

/* PLL outputs the stock image enables: main and bit 2 */
#define Q6CLK_OUTPUTS	0x5U

/* PLL state seen by the last q6clk_set_khz that started the PLL */
struct q6clk_trace {
	uint32_t mode_bypass, mode_reset, status_reset, mode_end, status_end;
	int32_t lock_cyc;	/* timer cycles to lock, or a negative errno */
};

struct q6clk_regs {
	uint32_t cmd_rcgr, cfg_rcgr, core_cbcr;
	uint32_t pll_mode, pll_l, pll_user, pll_user_u, pll_config, pll_status;
	struct q6clk_trace last;
};

/*
 * Run the core at khz, one of the Q6 corners (403200, 595200, 729600,
 * 864000, 921600, 998400) from PLL output src (core RCG select 1 or 2),
 * or 19200 for XO, with the PLL outputs in outputs (USER_CTL[3:0]: 1 main,
 * 2 aux, 4 aux2, 8 early). 0 or a negative errno: -EINVAL and -ERANGE
 * (above ZHEX_Q6_CLK_MAX_KHZ) change nothing; -EBUSY means an RCG update
 * did not complete, so the core may still run from the PLL, which is
 * left on; after any other error the core is on XO with the PLL off.
 * The LPI_CX rail must already be at the matching corner.
 */
int q6clk_set_khz(uint32_t khz, uint32_t src, uint32_t outputs);

/* Core cycles (UPCYCLE) per ms of the 19.2 MHz timer over ms milliseconds. */
uint32_t q6clk_measure_khz(uint32_t ms);

void q6clk_read(struct q6clk_regs *r);

#endif
