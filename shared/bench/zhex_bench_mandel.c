/*
 * Mandelbrot frame workload, the inner loop of zroot/apps/mandel's
 * fx_mandel.c at a fixed view.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "zhex_bench.h"

#define W		13
#define H		8
#define SS		2
#define MAX_ITER	256
#define FRAC		28
#define ONE		(1 << FRAC)
#define Q(x)		((int32_t)((x) * ONE))

static uint32_t iterate(int32_t cr, int32_t ci)
{
	int32_t zr = 0, zi = 0;
	int64_t zr2 = 0, zi2 = 0;
	uint32_t n = 0;

	while (n < MAX_ITER && zr2 + zi2 <= 4LL * ONE) {
		zi = 2 * (int32_t)(((int64_t)zr * zi) >> FRAC) + ci;
		zr = (int32_t)(zr2 - zi2) + cr;
		zr2 = ((int64_t)zr * zr) >> FRAC;
		zi2 = ((int64_t)zi * zi) >> FRAC;
		n++;
	}
	return n;
}

uint32_t zhex_bench_mandel(void)
{
	const int32_t cx = Q(-0.743643887037151), cy = Q(0.131825904205330);
	const int32_t scale = Q(3.2 / W) / 64;
	uint32_t total = 0;

	for (int32_t y = 0; y < H; y++) {
		for (int32_t x = 0; x < W; x++) {
			for (int32_t sy = 0; sy < SS; sy++) {
				for (int32_t sx = 0; sx < SS; sx++) {
					int32_t px = 2 * SS * x + 2 * sx + 1 - W * SS;
					int32_t py = 2 * SS * y + 2 * sy + 1 - H * SS;

					total += iterate(cx + (int32_t)(((int64_t)px * scale) / (2 * SS)),
							 cy + (int32_t)(((int64_t)py * scale) / (2 * SS)));
				}
			}
		}
	}
	return total;
}
