/*
 * Mandelbrot deep zoom in Q4.28 fixed point (the v66 core has no
 * double-precision multiply and the toolchain's soft-float runtime is
 * built for v68). Each LED is supersampled 2x2.
 *
 * Brightness is the rank of the LED's escape time among the escaping LEDs
 * of the frame, with the lower third off: deep in a zoom every LED escapes
 * after a similar number of iterations, and a fixed palette lit nearly the
 * whole panel at one level. Points inside the set stay dark.
 *
 * A dive ends early once the frame has lost its structure for a moment:
 * past the fixed-point precision every LED escapes alike, and a zoom into
 * a mini-brot ends inside the set.
 *
 * The escape-time loop is the C one below or, with ZHEX_MOJO, the same
 * loop in Mojo (shared/bench/zhex_bench_mandel.mojo); c->kernel picks one
 * per frame.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include "fx.h"
#ifdef ZHEX_MOJO
#include "zhex_bench.h"
#endif

#define SS		2
#define MAX_ITER	256
#define FRAC		28
#define ONE		(1 << FRAC)
#define Q(x)		((int32_t)((x) * ONE))
#define MIN_SCALE	64	/* ~2.4e-7 per LED, 4 sub-samples stay distinct */
#define START_SCALE	Q(3.2 / ZHEX_W)
#define FLAT_FRAMES	12	/* half a second */

/* Zoom targets on the boundary, cycled after each dive. */
static const int32_t targets[][2] = {
	{ Q(-0.743643887037151), Q(0.131825904205330) },	/* Seahorse valley */
	{ Q(-0.101096363845622), Q(0.956286510809142) },
	{ Q(-1.250660299491875), Q(0.020120049813890) },
	{ Q(0.360240443437614), Q(-0.641313061064803) },
};

static uint32_t max_iter, target, iter_acc, flat;
static int32_t scale;

static inline int32_t qmul(int32_t a, int32_t b)
{
	return (int32_t)(((int64_t)a * b) >> FRAC);
}

static uint32_t iterate(int32_t cr, int32_t ci, uint32_t limit)
{
	int32_t zr = 0, zi = 0;
	int64_t zr2 = 0, zi2 = 0;
	uint32_t n = 0;

	/*
	 * |z|^2 <= 4 keeps zr and zi within Q4.28 (|x| < 8) for |c| < 4; the
	 * squares can reach 49 and are only bounded once tested, so keep them
	 * in 64 bits.
	 */
	while (n < limit && zr2 + zi2 <= 4LL * ONE) {
		zi = 2 * qmul(zr, zi) + ci;
		zr = (int32_t)(zr2 - zi2) + cr;
		zr2 = ((int64_t)zr * zr) >> FRAC;
		zi2 = ((int64_t)zi * zi) >> FRAC;
		n++;
	}
	return n;
}

const struct fx_kernel_impl fx_kernels[FX_KERNEL_COUNT] = {
	[FX_KERNEL_C] = { "c", iterate },
#ifdef ZHEX_MOJO
	[FX_KERNEL_MOJO] = { "mojo", zhex_mandel_iterate_mojo },
#else
	[FX_KERNEL_MOJO] = { "mojo", NULL },
#endif
};

int fx_kernel_lookup(const char *name)
{
	for (int k = 0; k < FX_KERNEL_COUNT; k++) {
		if (strcmp(name, fx_kernels[k].name) == 0) {
			return k;
		}
	}
	return -1;
}

int fx_kernel_check(uint32_t k, const char **why)
{
	if (k >= FX_KERNEL_COUNT) {
		*why = "unknown kernel";
		return -1;
	}
	if (!fx_kernels[k].iterate) {
		*why = "mojo kernel not in this build (built without MOJO_OBJ)";
		return -1;
	}
	*why = NULL;
	return 0;
}

void fx_mandel_start(struct fx_ctx *c)
{
	(void)c;
	scale = START_SCALE;
	max_iter = 48;
	iter_acc = 0;
	flat = 0;
	target = 0;
}

void fx_mandel_render(struct fx_ctx *c, uint8_t *pix)
{
	/* escape-time key per LED, 0 = inside the set */
	uint32_t key[ZHEX_NPIX], lit = 0, kmin = UINT32_MAX, kmax = 0;
	int32_t cx = targets[target][0], cy = targets[target][1];
	uint32_t (*it)(int32_t, int32_t, uint32_t) =
		c->kernel < FX_KERNEL_COUNT ? fx_kernels[c->kernel].iterate : NULL;

	if (!it) {
		it = iterate;
	}

	for (uint32_t y = 0; y < ZHEX_H; y++) {
		for (uint32_t x = 0; x < ZHEX_W; x++) {
			uint32_t esc = 0, sum = 0;

			for (uint32_t sy = 0; sy < SS; sy++) {
				for (uint32_t sx = 0; sx < SS; sx++) {
					/* sub-sample offset from the centre, in 1/(2*SS) LED units */
					int32_t px = (int32_t)(2 * SS * x + 2 * sx + 1) - (int32_t)(ZHEX_W * SS);
					int32_t py = (int32_t)(2 * SS * y + 2 * sy + 1) - (int32_t)(ZHEX_H * SS);
					uint32_t n = it(cx + (int32_t)(((int64_t)px * scale) / (2 * SS)),
							cy + (int32_t)(((int64_t)py * scale) / (2 * SS)),
							max_iter);

					if (n < max_iter) {
						esc++;
						sum += n;
					}
				}
			}
			/* slower escape and more escaping sub-samples rank higher */
			uint32_t k = esc ? (sum * 16U) / esc + esc : 0;

			key[y * ZHEX_W + x] = k;
			if (k) {
				lit++;
				kmin = k < kmin ? k : kmin;
				kmax = k > kmax ? k : kmax;
			}
		}
	}
	for (uint32_t k = 0; k < ZHEX_NPIX; k++) {
		uint32_t below = 0;
		int32_t v;

		if (key[k] == 0) {
			pix[k] = 0;
			continue;
		}
		for (uint32_t j = 0; j < ZHEX_NPIX; j++) {
			below += key[j] != 0 && key[j] < key[k];
		}
		/* rank 0..lit-1 onto -7..15: the lowest third stays off */
		v = (int32_t)(((below + 1) * 22U) / lit) - 7;
		pix[k] = (uint8_t)(v < 0 ? 0 : v > 15 ? 15 : v);
	}
	c->compute_hint = (uint32_t)scale;

	/* 1/64 closer per frame at speed 100 */
	scale -= (int32_t)(((int64_t)scale * c->speed) / 6400);
	/* deeper zoom needs more iterations to resolve the boundary */
	iter_acc += c->speed;
	if (iter_acc >= 800U) {
		iter_acc -= 800U;
		if (max_iter < MAX_ITER) {
			max_iter++;
		}
	}
	/* fewer than 8 escaping LEDs, or all alike: nothing left to show */
	flat = lit < 8 || kmin == kmax ? flat + 1 : 0;
	if (scale < MIN_SCALE || flat >= FLAT_FRAMES) {
		flat = 0;
		scale = START_SCALE;
		max_iter = 48;
		target = (target + 1) % (sizeof(targets) / sizeof(targets[0]));
	}
}
