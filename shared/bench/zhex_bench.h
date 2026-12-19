/*
 * Fixed workloads run unchanged on the ADSP and on the STM32 so their
 * times compare: one Mandelbrot LED frame and one Edge Impulse motion
 * inference. Each returns a checksum that must match across CPUs.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef ZHEX_BENCH_H_
#define ZHEX_BENCH_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The 13x8 demo frame, 2x2 supersampled, 256 iterations, Q4.28, at a fixed
 * point of the Seahorse valley zoom; returns the total iteration count.
 */
uint32_t zhex_bench_mandel(void);

/* The same frame from zhex_bench_mandel.mojo */
uint32_t zhex_bench_mandel_mojo(void);

/* Escape time of c = cr + i ci in Q4.28, at most max_iter iterations: the
 * live effect's loop (fx_mandel.c) from zhex_bench_mandel.mojo.
 */
uint32_t zhex_mandel_iterate_mojo(int32_t cr, int32_t ci, uint32_t max_iter);

/* One classification of the fixed "wave" window; returns the top class
 * index, or -1 on a classifier error. *score is its score in 1/1000.
 */
int zhex_bench_ei(uint32_t *score);

#ifdef __cplusplus
}
#endif

#endif
