/*
 * Host test of the two Mandelbrot kernels, built with ZHEX_MOJO and the
 * Mojo kernel compiled for the host (tools/tests/fx-kernel-test.sh): the
 * bench frames total 54433 iterations each, and the live effect renders
 * the same frames with either kernel, checked by a CRC of every frame
 * through a full dive and the next target.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <string.h>
#include "fx.h"
#include "zhex_bench.h"

#define FRAMES	1300

static uint32_t crc32(uint32_t crc, const uint8_t *p, size_t n)
{
	crc = ~crc;
	while (n--) {
		crc ^= *p++;
		for (int k = 0; k < 8; k++) {
			crc = (crc >> 1) ^ (0xedb88320U & -(crc & 1));
		}
	}
	return ~crc;
}

static uint32_t dive(uint32_t kernel, uint32_t *crc_at)
{
	struct zhex_params p;
	struct fx_prog prog;
	struct fx_ctx c;
	uint8_t pix[ZHEX_NPIX];
	uint32_t crc = 0;

	fx_params_default(&p);
	memset(&c, 0, sizeof(c));
	c.p = &p;
	c.prog = &prog;
	c.speed = 100;
	c.rng = 1;
	c.kernel = kernel;
	fx_effects[ZHEX_FX_MANDEL].start(&c);
	for (uint32_t f = 0; f < FRAMES; f++) {
		c.dt_ms = 40;
		c.t_ms += 40;
		fx_effects[ZHEX_FX_MANDEL].render(&c, pix);
		crc = crc32(crc, pix, sizeof(pix));
		crc_at[f] = crc;
		c.frame++;
	}
	return crc;
}

int main(void)
{
	static uint32_t at_c[FRAMES], at_mojo[FRAMES];
	uint32_t c = zhex_bench_mandel(), m = zhex_bench_mandel_mojo(), f = 0;
	const char *why;
	int fails = 0;

	printf("bench frame: c %u, mojo %u iterations\n", c, m);
	fails += c != 54433 || m != 54433;
	fails += fx_kernel_check(FX_KERNEL_MOJO, &why) != 0;

	uint32_t crc_c = dive(FX_KERNEL_C, at_c), crc_m = dive(FX_KERNEL_MOJO, at_mojo);

	while (f < FRAMES && at_c[f] == at_mojo[f]) {
		f++;
	}
	printf("live effect: crc c %08x, mojo %08x, %u of %u frames identical\n", crc_c, crc_m,
	       f, FRAMES);
	fails += f != FRAMES;
	puts(fails ? "fx-kernel-test: FAIL" : "fx-kernel-test: PASS");
	return fails != 0;
}
