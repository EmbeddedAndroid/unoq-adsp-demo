/*
 * LED matrix effects for the Arduino UNO Q, rendered on the Agatti ADSP.
 * Frames go into a ring in memory shared with Linux; the Linux relay
 * forwards the newest frame over SPI to the STM32 that drives the 13x8
 * matrix. Effects are chosen with the "fx" shell commands on the DSP
 * console (/dev/ttyHEX0) or by a parameter request in the control block.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <string.h>
#include <ramlog.h>
#include <hexagon_vm.h>
#include "app.h"

#define FPS		25
#define STATS_FRAMES	1500

/* the H2 boot VM breadcrumbs start at shared page + 0x180000 */
BUILD_ASSERT(ZHEX_FRAMES_OFF + sizeof(struct zhex_frames) <= ZHEX_CTRL_OFF);
BUILD_ASSERT(ZHEX_CTRL_OFF + sizeof(struct zhex_ctrl) <= 0x180000u);

static struct zhex_frames *const fr =
	(struct zhex_frames *)(ZHEX_SHM_BASE + ZHEX_FRAMES_OFF);
static struct zhex_ctrl *const ctl =
	(struct zhex_ctrl *)(ZHEX_SHM_BASE + ZHEX_CTRL_OFF);

/* Requests from the shell thread and the control block meet here. */
static K_MUTEX_DEFINE(req_lock);
static struct zhex_params pending, latest;
static struct fx_prog pending_prog, check_prog;
static bool have_pending;
static uint32_t kernel;		/* enum fx_kernel */

/* Owned by the frame loop. */
static struct zhex_params cur;
static struct fx_prog prog;
static struct fx_ctx ctx;
static struct app_stats stats;

int app_request(const struct zhex_params *p, const char **why)
{
	int rc;

	k_mutex_lock(&req_lock, K_FOREVER);
	rc = fx_params_check(p, &check_prog, why);
	if (rc == ZHEX_REQ_OK) {
		pending = *p;
		pending_prog = check_prog;
		latest = *p;
		have_pending = true;
	}
	k_mutex_unlock(&req_lock);
	return rc;
}

int app_kernel_set(uint32_t k, const char **why)
{
	if (fx_kernel_check(k, why)) {
		return -1;
	}
	k_mutex_lock(&req_lock, K_FOREVER);
	kernel = k;
	k_mutex_unlock(&req_lock);
	return 0;
}

uint32_t app_kernel(void)
{
	uint32_t k;

	k_mutex_lock(&req_lock, K_FOREVER);
	k = kernel;
	k_mutex_unlock(&req_lock);
	return k;
}

void app_params(struct zhex_params *p)
{
	k_mutex_lock(&req_lock, K_FOREVER);
	*p = latest;
	k_mutex_unlock(&req_lock);
}

void app_stats(struct app_stats *s)
{
	k_mutex_lock(&req_lock, K_FOREVER);
	*s = stats;
	k_mutex_unlock(&req_lock);
}

static void effect_start(void)
{
	const struct fx_effect *e = &fx_effects[cur.effect];

	ctx.t_ms = 0;
	ctx.frame = 0;
	ctx.rng = cur.seed * 2654435761U + 1U;
	if (ctx.rng == 0) {
		ctx.rng = 1;
	}
	if (e->start) {
		e->start(&ctx);
	}
	printk("fx: %s: %s\n", e->name, e->help);
	if (cur.effect == ZHEX_FX_RAMP) {
		printk("fx: ramp top rows, host level per column: 0 1 3 4 5 6 8 9 10 11 13 14 15\n"
		       "fx: ramp bottom rows, columns 0..7: host 0 2 .. 14 = driver level 0..7\n");
	}
}

static void take_pending(void)
{
	bool restart, pend, new_kernel;

	k_mutex_lock(&req_lock, K_FOREVER);
	new_kernel = ctx.kernel != kernel;
	ctx.kernel = kernel;
	pend = have_pending;
	if (pend) {
		restart = pending.effect != cur.effect || pending.seed != cur.seed;
		cur = pending;
		prog = pending_prog;
		have_pending = false;
	}
	k_mutex_unlock(&req_lock);
	if (new_kernel) {
		printk("fx: mandel kernel %s\n", fx_kernels[ctx.kernel].name);
	}
	if (!pend) {
		return;
	}
	ctx.speed = cur.speed;
	if (restart) {
		effect_start();
	}
	ctl->dsp.cur = cur;
	zhex_cache_clean(&ctl->dsp, sizeof(ctl->dsp));
}

/* Read the Linux half of the control block; Linux writes it uncached. */
static void ctrl_invalidate(void)
{
	hexagon_vm_cache(hvmc_dccleaninva, (uint32_t)(uintptr_t)ctl,
			 offsetof(struct zhex_ctrl, dsp));
	hexagon_vm_cache(hvmc_l2kill, 0, 0);
}

static void ctrl_init(void)
{
	ctrl_invalidate();
	memset(&ctl->dsp, 0, sizeof(ctl->dsp));
	/* a request or input left from before this boot is not replayed */
	ctl->dsp.req_done = ctl->req_seq;
	ctl->dsp.in_rd = ctl->in_wr;
	ctl->dsp.cur = cur;
	ctl->dsp.magic = ZHEX_CTRL_MAGIC;
	zhex_cache_clean(&ctl->dsp, sizeof(ctl->dsp));
}

static void ctrl_poll(void)
{
	uint32_t seq;

	ctrl_invalidate();
	if (ctl->magic != ZHEX_CTRL_MAGIC) {
		return;
	}
	if (app_shell_input_pending(ctl)) {
		app_shell_kick();
	}
	seq = ctl->req_seq;
	if (seq == 0 || seq == ctl->dsp.req_done) {
		return;
	}
	uint32_t st;
	const char *why = "unsupported control block version";

	if (ctl->version != ZHEX_CTRL_VERSION) {
		st = ZHEX_REQ_VERSION;
	} else {
		struct zhex_params p;

		memcpy(&p, (const void *)&ctl->req, sizeof(p));
		st = (uint32_t)app_request(&p, &why);
	}
	if (st == ZHEX_REQ_OK) {
		printk("fx: request %u from Linux applied\n", seq);
	} else {
		printk("fx: request %u from Linux rejected: %s\n", seq, why);
	}
	ctl->dsp.req_status = st;
	ctl->dsp.req_done = seq;
	zhex_cache_clean(&ctl->dsp, sizeof(ctl->dsp));
}

int main(void)
{
	uint32_t seq = 0;
	uint32_t period = sys_clock_hw_cycles_per_sec() / FPS;

	memset(fr, 0, sizeof(*fr));
	fr->version = 1;
	fr->width = ZHEX_W;
	fr->height = ZHEX_H;
	fr->slots = ZHEX_SLOTS;
	fr->fps_target = FPS;
	strncpy(fr->fp, CONFIG_ZHEX_FINGERPRINT, sizeof(fr->fp) - 1);
	fr->magic = ZHEX_FRAMES_MAGIC;
	zhex_cache_clean(fr, sizeof(*fr));

	printk("zhex fx: %s on %s, %ux%u, %d fps target\n",
	       CONFIG_ZHEX_FINGERPRINT, CONFIG_BOARD_TARGET, ZHEX_W, ZHEX_H, FPS);

	fx_params_default(&cur);
	latest = cur;
	(void)fx_compile(cur.expr, &prog);
	ctx.p = &cur;
	ctx.prog = &prog;
	ctx.speed = cur.speed;
	ctrl_init();
	effect_start();
	app_shell_start(ctl);

	uint32_t next = k_cycle_get_32();
	uint32_t last_ms = k_uptime_get_32(), t_rem = 0;
	uint32_t worst = 0, total = 0;
	uint32_t shown = ZHEX_FX_COUNT;

	for (;;) {
		struct zhex_frame *f = &fr->f[(seq + 1) % ZHEX_SLOTS];
		const struct fx_effect *e;
		uint32_t now_ms = k_uptime_get_32();
		uint32_t c0;

		ctrl_poll();
		take_pending();
		e = &fx_effects[cur.effect];

		/* effect time runs at speed percent of wall time */
		t_rem += (now_ms - last_ms) * cur.speed;
		last_ms = now_ms;
		ctx.dt_ms = t_rem / 100U;
		t_rem %= 100U;
		ctx.t_ms += ctx.dt_ms;
		ctx.compute_hint = 0;
		ctx.shown = cur.effect;

		c0 = k_cycle_get_32();
		e->render(&ctx, f->pix);
		if (!e->raw) {
			fx_post(&cur, f->pix);
		}
		uint32_t us = k_cyc_to_us_floor32(k_cycle_get_32() - c0);

		ctx.frame++;
		f->compute_us = us;
		f->uptime_ms = k_uptime_get_32();
		f->zoom_q16 = ctx.compute_hint;
		f->effect = (uint8_t)ctx.shown;
		if (cur.effect == ZHEX_FX_AUTO && ctx.shown != shown) {
			printk("fx: auto: %s\n", fx_effects[ctx.shown].name);
		}
		shown = ctx.shown;
		f->seq = ++seq;
		zhex_cache_clean(f, sizeof(*f));
		fr->head = seq;
		zhex_cache_clean((const void *)&fr->head, sizeof(fr->head));
		ctl->dsp.frame_ms = ctx.t_ms;

		if (seq <= 3) {
			printk("zhex fx: frame %u rendered in %u us\n", seq, us);
		}
		total += us;
		worst = us > worst ? us : worst;
		k_mutex_lock(&req_lock, K_FOREVER);
		stats.frames = seq;
		stats.last_us = us;
		stats.worst_us = worst;
		k_mutex_unlock(&req_lock);
		if (seq % STATS_FRAMES == 0) {
			printk("zhex fx: frame %u effect %s%s%s avg %u us worst %u us\n", seq,
			       e->name, cur.effect == ZHEX_FX_MANDEL ? " kernel " : "",
			       cur.effect == ZHEX_FX_MANDEL ? fx_kernels[ctx.kernel].name : "",
			       total / STATS_FRAMES, worst);
			total = worst = 0;
		}

		next += period;
		int32_t wait = (int32_t)(next - k_cycle_get_32());

		if (wait > 0) {
			k_usleep(k_cyc_to_us_floor32(wait));
		} else {
			next = k_cycle_get_32();
		}
	}
	return 0;
}
