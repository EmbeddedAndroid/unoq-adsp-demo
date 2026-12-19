/*
 * Edge Impulse workload: run_classifier on one synthetic "wave" window
 * from a fixed seed, so every run and every CPU classifies the same data.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>

#include "edge-impulse-sdk/classifier/ei_run_classifier.h"
#include "zhex_bench.h"
#include "ei_motion.h"

static float bench_win[EI_MOTION_LEN];

static int bench_data(size_t offset, size_t length, float *dst)
{
	memcpy(dst, bench_win + offset, length * sizeof(float));
	return 0;
}

extern "C" int zhex_bench_ei(uint32_t *score)
{
	ei_impulse_result_t r = {};
	signal_t sig;
	uint32_t rng = 0x5eed1234U;
	int top = 0;

	ei_motion_window(EI_MOTION_WAVE, &rng, bench_win);
	sig.total_length = EI_MOTION_LEN;
	sig.get_data = &bench_data;
	if (run_classifier(&sig, &r, false) != EI_IMPULSE_OK) {
		return -1;
	}
	for (int i = 1; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
		if (r.classification[i].value > r.classification[top].value) {
			top = i;
		}
	}
	*score = (uint32_t)(r.classification[top].value * 1000.0f + 0.5f);
	return top;
}
