/*
 * Effects for the 13x8 LED matrix. Portable C (no Zephyr headers) so the
 * same sources build into the host unit test (tests/fx_test.c).
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef ZHEX_FX_H_
#define ZHEX_FX_H_

#include <stdint.h>
#include <stddef.h>
#include <zhex_shm.h>
#include "fx_expr.h"

struct fx_ctx {
	uint32_t t_ms;		/* effect time: wall time scaled by speed */
	uint32_t dt_ms;		/* effect time since the previous frame */
	uint32_t frame;		/* frames since the effect was selected */
	uint32_t rng;
	uint32_t speed;		/* percent */
	const struct zhex_params *p;
	const struct fx_prog *prog;
	uint32_t compute_hint;	/* effect-defined value for the frame record */
	uint32_t shown;		/* effect on the panel; auto sets the one it runs */
	uint32_t kernel;	/* enum fx_kernel: Mandelbrot escape-time loop */
};

struct fx_effect {
	const char *name;
	const char *help;
	void (*start)(struct fx_ctx *c);
	void (*render)(struct fx_ctx *c, uint8_t *pix);
	int raw;		/* skip the brightness/contrast post-processing */
};

extern const struct fx_effect fx_effects[ZHEX_FX_COUNT];

uint32_t fx_rand(struct fx_ctx *c);

/* Check every field of p; 0 if valid, else ZHEX_REQ_E* and *why set. */
int fx_params_check(const struct zhex_params *p, struct fx_prog *prog, const char **why);
void fx_params_default(struct zhex_params *p);
int fx_lookup(const char *name);

/* Apply brightness and contrast to a rendered frame in place. */
void fx_post(const struct zhex_params *p, uint8_t *pix);

/* Mandelbrot (fx_mandel.c) */
void fx_mandel_start(struct fx_ctx *c);
void fx_mandel_render(struct fx_ctx *c, uint8_t *pix);

/*
 * Escape-time loops the Mandelbrot effect can run, chosen at run time. The
 * Mojo one is linked only when the app is built with ZHEX_MOJO (MOJO_OBJ
 * in tools/build-adsp.sh); otherwise its iterate is NULL.
 */
enum fx_kernel { FX_KERNEL_C, FX_KERNEL_MOJO, FX_KERNEL_COUNT };
struct fx_kernel_impl {
	const char *name;
	uint32_t (*iterate)(int32_t cr, int32_t ci, uint32_t max_iter);
};
extern const struct fx_kernel_impl fx_kernels[FX_KERNEL_COUNT];
int fx_kernel_lookup(const char *name);
/* 0 if kernel k is in this build, else -1 and *why set */
int fx_kernel_check(uint32_t k, const char **why);

/*
 * Edge Impulse effect: the classifier (ei.cpp) publishes each inference;
 * the effect draws the newest. fx_ei_drawn changes while the effect is on
 * the panel, so the classifier runs only then.
 */
#define FX_EI_CLASSES	4
struct fx_ei_result {
	uint32_t n;			/* inference number, from 1 */
	uint8_t input;			/* motion fed to the model, label order */
	uint8_t top;			/* top class */
	uint8_t pct[FX_EI_CLASSES];	/* score per class, percent */
};
void fx_ei_publish(const struct fx_ei_result *r);
uint32_t fx_ei_drawn(void);

/* Spectrum analyser (fx_spectrum.c) */
void fx_spectrum_start(struct fx_ctx *c);
void fx_spectrum_render(struct fx_ctx *c, uint8_t *pix);

#endif
