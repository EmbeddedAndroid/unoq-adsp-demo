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

/* steps the stock image runs before the PLL (q6clk.c prepare) */
#define Q6CLK_PREP_SS03C	0x1U	/* QDSP6SS +0x03c = 1 */
#define Q6CLK_PREP_AON		0x2U	/* LPASS AON boot-complete handshake */
#define Q6CLK_PREP_SCC		0x4U	/* SSC_SCC RCG and enables */
#define Q6CLK_PREP_DEFAULT	Q6CLK_PREP_SS03C

/* PLL state seen by the last q6clk_set_khz that started the PLL */
struct q6clk_trace {
	uint32_t mode_bypass, mode_reset, status_reset, mode_end, status_end;
	int32_t lock_cyc;	/* timer cycles to lock, or a negative errno */
	uint32_t aon, scc;	/* AON_HM_CLK and SSC_SCC CFG after the prepare step */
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
 * 2 aux, 4 aux2, 8 early), after the Q6CLK_PREP_* steps (first call per
 * boot only). 0 or a negative errno; on failure the core is on XO.
 * The LPI_CX rail must already be at the matching corner.
 */
int q6clk_set_khz(uint32_t khz, uint32_t src, uint32_t outputs, uint32_t steps);

/* Core cycles (UPCYCLE) per ms of the 19.2 MHz timer over ms milliseconds. */
uint32_t q6clk_measure_khz(uint32_t ms);

void q6clk_read(struct q6clk_regs *r);

#endif
