/*
 * QDSP6 core clock: bring up the QDSP6SS Spark PLL and move the core RCG
 * onto it. The sequence and values follow Qualcomm's own ADSP image for
 * this chip (its pre-MMU boot hook): the PLL runs its VCO in the
 * 0.5-1 GHz band with a fixed calibration L, and 403.2 MHz is 806.4 MHz
 * divided by two. Register offsets are LPASS_QDSP6V66SS_PUB in IPcat
 * agatti_1.0; the boot VM maps the block as device memory (ZHEX_LINEAR).
 *
 * The stock image also completes the LPASS AON boot handshake and sets
 * up an SSC_SCC clock first. Both stores fault from this guest and the
 * SSC_SCC registers ignore writes from Linux, so those steps are opt-in
 * (Q6CLK_PREP_AON, Q6CLK_PREP_SCC). Without them the lock detector is
 * unreliable: lock may take milliseconds or never come, and even after
 * lock the RCG switch can time out. Any failure leaves the core on XO.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include "q6clk.h"

#define PUB			0x0a400000U
#define CORE_CBCR		0x020U
#define CORE_CMD_RCGR		0x028U
#define CORE_CFG_RCGR		0x02cU
#define SS_03C			0x03cU
#define PLL_MODE		0x200U
#define PLL_L_VAL		0x204U
#define PLL_ALPHA_VAL		0x208U
#define PLL_ALPHA_VAL_U		0x20cU
#define PLL_USER_CTL		0x210U
#define PLL_USER_CTL_U		0x214U
#define PLL_CONFIG_CTL		0x218U
#define PLL_TEST_CTL		0x21cU
#define PLL_TEST_CTL_U		0x220U
#define PLL_STATUS		0x224U

/* LPASS_LPASS_AON_HM_CLK: bit 0 requests, bit 5 reports boot complete */
#define AON_HM_CLK		0x0a763000U
#define AON_HM_DONE		BIT(5)
/* SSC_SCC: an RCG (CMD at +0, CFG at +4) and two enables, names unknown */
#define SSC_SCC			0x0ac00000U

#define MODE_LOCK_DET		BIT(31)
#define MODE_RESET_N		BIT(2)
#define MODE_BYPASSNL		BIT(1)
#define MODE_OUTCTRL		BIT(0)

#define USER_VCO_SEL(x)		((uint32_t)(x) << 20)
#define USER_POST_DIV(x)	((uint32_t)(x) << 8)
#define USER_OUT_MASK		0xfU
#define USER_U_CAL_L(x)		((uint32_t)(x) << 16)
#define USER_U_LOCK_DET		BIT(2)

#define PLL_CONFIG_VAL		0x4001055bU
#define PLL_TEST_U_VAL		0x1U
#define PLL_VCO_SEL		2U
#define PLL_CAL_L		0x2aU

#define CMD_UPDATE		BIT(0)
#define CFG_SRC_SEL(x)		((uint32_t)(x) << 8)
#define CFG_SRC_SEL_MASK	(7U << 8)
#define CFG_SRC_DIV1		1U
#define CFG_MASK		0x71fU

#define XO_KHZ			19200U
/* 10 ms of the 19.2 MHz timer */
#define POLL_TIMEOUT_CYC	192000U

static const struct {
	uint32_t khz;
	uint8_t l;
	uint8_t post_div;
} plls[] = {
	{ 403200, 0x2a, 1 },
	{ 595200, 0x1f, 0 },
	{ 729600, 0x26, 0 },
	{ 864000, 0x2d, 0 },
	{ 921600, 0x30, 0 },
	{ 998400, 0x34, 0 },
};

static struct q6clk_trace last;
/* Q6CLK_PREP_* steps done since this DSP boot */
static uint32_t prepared;

static inline uint32_t rd_abs(uint32_t a)
{
	return *(volatile uint32_t *)a;
}

static inline void wr_abs(uint32_t a, uint32_t v)
{
	*(volatile uint32_t *)a = v;
	__asm__ volatile("syncht" ::: "memory");
}

static inline uint32_t rd(uint32_t off)
{
	return rd_abs(PUB + off);
}

static inline void wr(uint32_t off, uint32_t v)
{
	wr_abs(PUB + off, v);
}

/* poll until (reg & mask) == want, at most POLL_TIMEOUT_CYC; elapsed cycles or -ETIMEDOUT */
static int poll(uint32_t a, uint32_t mask, uint32_t want)
{
	uint32_t t0 = k_cycle_get_32(), dt;

	do {
		dt = k_cycle_get_32() - t0;
		if ((rd_abs(a) & mask) == want) {
			return (int)dt;
		}
	} while (dt < POLL_TIMEOUT_CYC);
	return -ETIMEDOUT;
}

static int rcg_switch(uint32_t cmd, uint32_t cfg, uint32_t val)
{
	wr_abs(cfg, (rd_abs(cfg) & ~CFG_MASK) | val);
	wr_abs(cmd, rd_abs(cmd) | CMD_UPDATE);
	return poll(cmd, CMD_UPDATE, 0) < 0 ? -ETIMEDOUT : 0;
}

/*
 * What the stock image does before it starts the PLL; steps selects
 * them (Q6CLK_PREP_*), each runs at most once per boot. The AON and
 * SSC_SCC stores fault from this guest.
 */
static int prepare(uint32_t steps)
{
	int ret;

	steps &= ~prepared;
	if (steps & Q6CLK_PREP_SS03C) {
		wr(SS_03C, 1);
		prepared |= Q6CLK_PREP_SS03C;
	}
	if (steps & Q6CLK_PREP_AON) {
		wr_abs(AON_HM_CLK, rd_abs(AON_HM_CLK) | BIT(0));
		ret = poll(AON_HM_CLK, AON_HM_DONE, AON_HM_DONE);
		last.aon = rd_abs(AON_HM_CLK);
		if (ret < 0) {
			return -ENODEV;
		}
		prepared |= Q6CLK_PREP_AON;
	}
	if (steps & Q6CLK_PREP_SCC) {
		ret = rcg_switch(SSC_SCC, SSC_SCC + 4, CFG_SRC_SEL(2) | CFG_SRC_DIV1);
		last.scc = rd_abs(SSC_SCC + 4);
		if (ret < 0) {
			return -ENXIO;
		}
		wr_abs(SSC_SCC + 0x1014, rd_abs(SSC_SCC + 0x1014) | BIT(0));
		wr_abs(SSC_SCC + 0x3020, 1);
		prepared |= Q6CLK_PREP_SCC;
	}
	return 0;
}

int q6clk_set_khz(uint32_t khz, uint32_t src, uint32_t outputs, uint32_t steps)
{
	size_t n;
	int ret;

	for (n = 0; n < ARRAY_SIZE(plls) && plls[n].khz != khz; n++) {
	}
	if (khz != XO_KHZ && n == ARRAY_SIZE(plls)) {
		return -EINVAL;
	}
	if (src == 0 || src > 2 || (outputs & ~USER_OUT_MASK)) {
		return -EINVAL;
	}

	/*
	 * Off the PLL first: its L and dividers only change while it is
	 * off. On XO already (as after reset) the RCG is left alone; an
	 * update there never completes.
	 */
	if (rd(CORE_CFG_RCGR) & CFG_SRC_SEL_MASK) {
		ret = rcg_switch(PUB + CORE_CMD_RCGR, PUB + CORE_CFG_RCGR, 0);
		if (ret < 0) {
			return ret;
		}
	}
	wr(PLL_MODE, 0);
	if (khz == XO_KHZ) {
		return 0;
	}
	ret = prepare(steps);
	if (ret < 0) {
		return ret;
	}
	wr(PLL_CONFIG_CTL, PLL_CONFIG_VAL);
	wr(PLL_TEST_CTL, 0);
	wr(PLL_TEST_CTL_U, PLL_TEST_U_VAL);
	wr(PLL_L_VAL, plls[n].l);
	wr(PLL_ALPHA_VAL, 0);
	wr(PLL_ALPHA_VAL_U, 0);
	wr(PLL_USER_CTL, outputs | USER_VCO_SEL(PLL_VCO_SEL) | USER_POST_DIV(plls[n].post_div));
	wr(PLL_USER_CTL_U, USER_U_CAL_L(PLL_CAL_L) | USER_U_LOCK_DET);
	wr(PLL_MODE, MODE_BYPASSNL);
	k_busy_wait(5);
	last.mode_bypass = rd(PLL_MODE);
	wr(PLL_MODE, MODE_BYPASSNL | MODE_RESET_N);
	k_busy_wait(50);
	last.mode_reset = rd(PLL_MODE);
	last.status_reset = rd(PLL_STATUS);
	ret = poll(PUB + PLL_MODE, MODE_LOCK_DET, MODE_LOCK_DET);
	last.lock_cyc = ret;
	last.mode_end = rd(PLL_MODE);
	last.status_end = rd(PLL_STATUS);
	if (ret < 0) {
		wr(PLL_MODE, 0);
		return -EIO;
	}
	wr(PLL_MODE, MODE_BYPASSNL | MODE_RESET_N | MODE_OUTCTRL);
	ret = rcg_switch(PUB + CORE_CMD_RCGR, PUB + CORE_CFG_RCGR,
			 CFG_SRC_SEL(src) | CFG_SRC_DIV1);
	if (ret < 0) {
		/*
		 * Back to XO. Should the switch to the PLL have completed
		 * late and this one not, the core may run from the PLL:
		 * leave it on.
		 */
		if (rcg_switch(PUB + CORE_CMD_RCGR, PUB + CORE_CFG_RCGR, 0) < 0) {
			return -EBUSY;
		}
		wr(PLL_MODE, 0);
	}
	return ret;
}

uint32_t q6clk_measure_khz(uint32_t ms)
{
	uint64_t p0, p1, t0, t1;
	unsigned int key = irq_lock();

	__asm__ volatile("%0 = upcycle" : "=r"(p0));
	t0 = k_cycle_get_64();
	k_busy_wait(ms * 1000U);
	__asm__ volatile("%0 = upcycle" : "=r"(p1));
	t1 = k_cycle_get_64();
	irq_unlock(key);
	if (t1 == t0) {
		return 0;
	}
	return (uint32_t)((p1 - p0) * (sys_clock_hw_cycles_per_sec() / 1000U) / (t1 - t0));
}

void q6clk_read(struct q6clk_regs *r)
{
	r->cmd_rcgr = rd(CORE_CMD_RCGR);
	r->cfg_rcgr = rd(CORE_CFG_RCGR);
	r->core_cbcr = rd(CORE_CBCR);
	r->pll_mode = rd(PLL_MODE);
	r->pll_l = rd(PLL_L_VAL);
	r->pll_user = rd(PLL_USER_CTL);
	r->pll_user_u = rd(PLL_USER_CTL_U);
	r->pll_config = rd(PLL_CONFIG_CTL);
	r->pll_status = rd(PLL_STATUS);
	r->last = last;
}

static int q6clk_init(void)
{
	uint32_t before = q6clk_measure_khz(20), after;
	int ret = 0;

	if (CONFIG_ZHEX_Q6_CLK_KHZ != XO_KHZ) {
		ret = q6clk_set_khz(CONFIG_ZHEX_Q6_CLK_KHZ, CONFIG_ZHEX_Q6_PLL_SRC, Q6CLK_OUTPUTS,
				    Q6CLK_PREP_DEFAULT);
	}
	after = q6clk_measure_khz(20);
	printk("zhex clk: core %u kHz at boot, %u kHz after setting %u kHz (%d)\n",
	       before, after, CONFIG_ZHEX_Q6_CLK_KHZ, ret);
	return 0;
}

SYS_INIT(q6clk_init, APPLICATION, 0);
