/*
 * Zephyr shell on the DSP console: output goes to the RAM log ring that
 * the Linux relay shows as /dev/ttyHEX0, input comes from the ring the
 * relay fills with what is typed there (struct zhex_ctrl in[]). The frame
 * loop notices pending input once per frame and wakes the shell thread.
 * Also the "fx" commands.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>
#include <stdlib.h>
#include <string.h>
#include <ramlog.h>
#include <hexagon_vm.h>
#include "app.h"

struct ring_shell {
	shell_transport_handler_t handler;
	void *context;
	struct zhex_ctrl *ctl;
};

static struct ring_shell ring;

static void ring_invalidate(const struct zhex_ctrl *ctl)
{
	hexagon_vm_cache(hvmc_dccleaninva, (uint32_t)(uintptr_t)ctl,
			 offsetof(struct zhex_ctrl, dsp));
	hexagon_vm_cache(hvmc_l2kill, 0, 0);
}

bool app_shell_input_pending(const struct zhex_ctrl *ctl)
{
	return ring.handler != NULL && ctl->in_wr != ctl->dsp.in_rd;
}

void app_shell_kick(void)
{
	ring.handler(SHELL_TRANSPORT_EVT_RX_RDY, ring.context);
}

static int ring_init(const struct shell_transport *transport, const void *config,
		     shell_transport_handler_t evt_handler, void *context)
{
	struct ring_shell *r = transport->ctx;

	r->context = context;
	r->handler = evt_handler;
	return 0;
}

static int ring_uninit(const struct shell_transport *transport)
{
	struct ring_shell *r = transport->ctx;

	r->handler = NULL;
	return 0;
}

static int ring_enable(const struct shell_transport *transport, bool blocking)
{
	return 0;
}

static int ring_write(const struct shell_transport *transport, const void *data, size_t length,
		      size_t *cnt)
{
	struct ring_shell *r = transport->ctx;

	zhex_ramlog_write(data, length);
	*cnt = length;
	r->handler(SHELL_TRANSPORT_EVT_TX_RDY, r->context);
	return 0;
}

static int ring_read(const struct shell_transport *transport, void *data, size_t length,
		     size_t *cnt)
{
	struct ring_shell *r = transport->ctx;
	struct zhex_ctrl *ctl = r->ctl;
	uint8_t *out = data;
	uint32_t wr, rd;
	size_t n = 0;

	ring_invalidate(ctl);
	if (ctl->magic != ZHEX_CTRL_MAGIC) {
		*cnt = 0;
		return 0;
	}
	wr = ctl->in_wr;
	rd = ctl->dsp.in_rd;
	/* the relay restarted, or more arrived than the ring holds */
	if (wr - rd > ZHEX_IN_SIZE) {
		rd = wr;
	}
	while (rd != wr && n < length) {
		out[n++] = (uint8_t)ctl->in[rd % ZHEX_IN_SIZE];
		rd++;
	}
	ctl->dsp.in_rd = rd;
	zhex_cache_clean(&ctl->dsp.in_rd, sizeof(ctl->dsp.in_rd));
	*cnt = n;
	return 0;
}

static const struct shell_transport_api ring_api = {
	.init = ring_init,
	.uninit = ring_uninit,
	.enable = ring_enable,
	.write = ring_write,
	.read = ring_read,
};

static struct shell_transport ring_transport = {
	.api = &ring_api,
	.ctx = &ring,
};

SHELL_DEFINE(shell_ring, "zhex:~$ ", &ring_transport, 0, 0, SHELL_FLAG_OLF_CRLF);

void app_shell_start(struct zhex_ctrl *ctl)
{
	static const struct shell_backend_config_flags flags = {
		.echo = 1,
		.mode_delete = 1,
		.use_vt100 = 1,
	};

	ring.ctl = ctl;
	shell_init(&shell_ring, NULL, flags, false, 0);
}

/* fx commands */

static int apply(const struct shell *sh, const struct zhex_params *p)
{
	const char *why;
	int rc = app_request(p, &why);

	if (rc != ZHEX_REQ_OK) {
		shell_error(sh, "fx: %s", why);
		return -EINVAL;
	}
	return 0;
}

static int number(const struct shell *sh, const char *s, uint32_t lo, uint32_t hi, uint32_t *v)
{
	char *end;
	unsigned long n = strtoul(s, &end, 10);

	if (*s == '\0' || *end != '\0' || n < lo || n > hi) {
		shell_error(sh, "fx: expected a number in %u..%u", lo, hi);
		return -EINVAL;
	}
	*v = (uint32_t)n;
	return 0;
}

#define EI_NAME(id, name) name,
static const char *const ei_inputs[] = { ZHEX_EI_LIST(EI_NAME) };
#undef EI_NAME

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct zhex_params p;
	struct app_stats s;

	app_params(&p);
	app_stats(&s);
	shell_print(sh, "effect %s speed %u bright %u contrast %u seed %u",
		    fx_effects[p.effect].name, p.speed, p.bright, p.contrast, p.seed);
	shell_print(sh, "expr \"%s\"", p.expr);
	shell_print(sh, "text \"%s\"", p.text);
	shell_print(sh, "ei input %s", ei_inputs[p.ei_input]);
	shell_print(sh, "mandel kernel %s (mojo %s)", fx_kernels[app_kernel()].name,
		    fx_kernels[FX_KERNEL_MOJO].iterate ? "built in" : "not built");
	shell_print(sh, "frame %u, last %u us, worst %u us this minute", s.frames, s.last_us,
		    s.worst_us);
	return 0;
}

static int cmd_list(const struct shell *sh, size_t argc, char **argv)
{
	struct zhex_params p;

	app_params(&p);
	for (int k = 0; k < ZHEX_FX_COUNT; k++) {
		shell_print(sh, "%c %-8s %s", k == (int)p.effect ? '*' : ' ', fx_effects[k].name,
			    fx_effects[k].help);
	}
	return 0;
}

static int set_u32(const struct shell *sh, char **argv, size_t off, uint32_t lo, uint32_t hi)
{
	struct zhex_params p;
	uint32_t v;

	if (number(sh, argv[1], lo, hi, &v)) {
		return -EINVAL;
	}
	app_params(&p);
	memcpy((uint8_t *)&p + off, &v, sizeof(v));
	return apply(sh, &p);
}

static int cmd_speed(const struct shell *sh, size_t argc, char **argv)
{
	return set_u32(sh, argv, offsetof(struct zhex_params, speed), ZHEX_SPEED_MIN,
		       ZHEX_SPEED_MAX);
}

static int cmd_bright(const struct shell *sh, size_t argc, char **argv)
{
	return set_u32(sh, argv, offsetof(struct zhex_params, bright), 1, ZHEX_LEVEL_MAX);
}

static int cmd_contrast(const struct shell *sh, size_t argc, char **argv)
{
	return set_u32(sh, argv, offsetof(struct zhex_params, contrast), 0, ZHEX_LEVEL_MAX);
}

static int cmd_seed(const struct shell *sh, size_t argc, char **argv)
{
	return set_u32(sh, argv, offsetof(struct zhex_params, seed), 0, UINT32_MAX);
}

/* Raw argument: the rest of the line, one pair of surrounding quotes dropped. */
static int copy_raw(const struct shell *sh, const char *s, char *dst, size_t len)
{
	size_t n = strlen(s);

	if (n >= 2 && (s[0] == '"' || s[0] == '\'') && s[n - 1] == s[0]) {
		s++;
		n -= 2;
	}
	if (n == 0 || n >= len) {
		shell_error(sh, "fx: expected 1..%u characters", (unsigned int)len - 1);
		return -EINVAL;
	}
	memcpy(dst, s, n);
	dst[n] = '\0';
	return 0;
}

static int cmd_effect(const struct shell *sh, size_t argc, char **argv)
{
	struct zhex_params p;
	int k = fx_lookup(argv[0]);

	if (k < 0) {
		return -EINVAL;
	}
	app_params(&p);
	p.effect = (uint32_t)k;
	if (argc > 1) {
		if (k == ZHEX_FX_EXPR && copy_raw(sh, argv[1], p.expr, sizeof(p.expr))) {
			return -EINVAL;
		}
		if (k == ZHEX_FX_TEXT && copy_raw(sh, argv[1], p.text, sizeof(p.text))) {
			return -EINVAL;
		}
		if (k == ZHEX_FX_EI) {
			p.ei_input = ZHEX_EI_COUNT;
			for (unsigned int i = 0; i < ZHEX_EI_COUNT; i++) {
				if (strcmp(argv[1], ei_inputs[i]) == 0) {
					p.ei_input = i;
				}
			}
			if (p.ei_input == ZHEX_EI_COUNT) {
				shell_error(sh, "fx: ei input: idle snake updown wave random auto");
				return -EINVAL;
			}
		}
	}
	if (apply(sh, &p)) {
		return -EINVAL;
	}
	shell_print(sh, "fx: %s", fx_effects[k].name);
	return 0;
}

/* "fx c", "fx mojo": the Mandelbrot effect with that escape-time kernel */
static int cmd_kernel(const struct shell *sh, size_t argc, char **argv)
{
	struct zhex_params p;
	const char *why;
	int k = fx_kernel_lookup(argv[0]);

	if (k < 0) {
		shell_error(sh, "fx: unknown kernel");
		return -EINVAL;
	}
	/* kernel first, so the first Mandelbrot frame already runs on it */
	if (app_kernel_set((uint32_t)k, &why)) {
		shell_error(sh, "fx: %s", why);
		return -EINVAL;
	}
	app_params(&p);
	p.effect = ZHEX_FX_MANDEL;
	if (apply(sh, &p)) {
		return -EINVAL;
	}
	shell_print(sh, "fx: mandel, %s kernel", fx_kernels[k].name);
	return 0;
}

/*
 * fx subcommands: the parameter commands, the kernel commands, then one per
 * effect in fx_effects
 */
static const struct shell_static_entry fx_cmds[] = {
	{ .syntax = "list", .help = "list the effects", .handler = cmd_list,
	  .args = { 1, 0 } },
	{ .syntax = "status", .help = "parameters in force and frame timing",
	  .handler = cmd_status, .args = { 1, 0 } },
	{ .syntax = "speed", .help = "<10..400> effect speed, percent", .handler = cmd_speed,
	  .args = { 2, 0 } },
	{ .syntax = "bright", .help = "<1..15> peak brightness", .handler = cmd_bright,
	  .args = { 2, 0 } },
	{ .syntax = "contrast", .help = "<0..15> levels below this are off",
	  .handler = cmd_contrast, .args = { 2, 0 } },
	{ .syntax = "seed", .help = "<n> random seed, restarts the effect", .handler = cmd_seed,
	  .args = { 2, 0 } },
	{ .syntax = "c", .help = "Mandelbrot with the C kernel", .handler = cmd_kernel,
	  .args = { 1, 0 } },
	{ .syntax = "mojo", .help = "Mandelbrot with the Mojo kernel", .handler = cmd_kernel,
	  .args = { 1, 0 } },
#ifdef CONFIG_ZHEX_Q6CLK
	{ .syntax = "bench", .help = "[runs] time the C and Mojo Mandelbrot frames",
	  .handler = app_fx_bench, .args = { 1, 1 } },
#endif
};

static void fx_get(size_t idx, struct shell_static_entry *e)
{
	memset(e, 0, sizeof(*e));
	if (idx < ARRAY_SIZE(fx_cmds)) {
		*e = fx_cmds[idx];
		return;
	}
	idx -= ARRAY_SIZE(fx_cmds);
	if (idx >= ZHEX_FX_COUNT) {
		return;
	}
	e->syntax = fx_effects[idx].name;
	e->help = fx_effects[idx].help;
	e->handler = cmd_effect;
	e->args.mandatory = 1;
	/* text and expr take the rest of the line, ei its input */
	e->args.optional = idx == ZHEX_FX_TEXT || idx == ZHEX_FX_EXPR ? SHELL_OPT_ARG_RAW :
			   idx == ZHEX_FX_EI ? 1 : 0;
}

SHELL_DYNAMIC_CMD_CREATE(sub_fx, fx_get);
SHELL_CMD_REGISTER(fx, &sub_fx,
		   "LED matrix effects; \"fx c\" or \"fx mojo\" picks the Mandelbrot kernel",
		   cmd_status);
