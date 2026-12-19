/*
 * Formula mode: f(t, i, x, y) in the style of tixy.land, compiled once to
 * a small stack program and evaluated per LED in Q16.16 fixed point.
 * |f| sets the brightness (1.0 = full), clamped to 0..1.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef ZHEX_FX_EXPR_H_
#define ZHEX_FX_EXPR_H_

#include <stdint.h>

#define FX_ONE		65536
#define FX_PROG_OPS	128
#define FX_STACK	16

struct fx_op {
	uint8_t op;
	uint8_t arg;
	int32_t v;
};

struct fx_prog {
	uint32_t n;
	struct fx_op ops[FX_PROG_OPS];
	int err_pos;		/* character offset of a compile error */
	const char *err;	/* static message, NULL when compiled */
};

/* 0 and a runnable program, or -1 with err and err_pos set. */
int fx_compile(const char *src, struct fx_prog *p);

/* t in Q16 seconds; i, x, y integers; rng state for random(). Q16 result. */
int32_t fx_eval(const struct fx_prog *p, int32_t t, int32_t i, int32_t x, int32_t y,
		uint32_t *rng);

int32_t fx_sin(int32_t a);

#endif
