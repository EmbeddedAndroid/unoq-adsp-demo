/*
 * Host check of the ei effect's inputs: draws N windows per motion from
 * zroot/apps/mandel/src/ei_motion.c, classifies them with the same Edge
 * Impulse export and SDK defines as the ADSP build, and fails unless every
 * motion is classified as itself at least MIN percent of the time.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "edge-impulse-sdk/classifier/ei_run_classifier.h"
#include "ei_motion.h"

static float win[EI_MOTION_LEN];

static int get_data(size_t offset, size_t length, float *dst)
{
	memcpy(dst, win + offset, length * sizeof(float));
	return 0;
}

static_assert(EI_MOTION_LEN == EI_CLASSIFIER_DSP_INPUT_FRAME_SIZE, "window size");
static_assert(EI_MOTION_COUNT == EI_CLASSIFIER_LABEL_COUNT, "label count");

int main(int argc, char **argv)
{
	static const char *const name[] = { "idle", "snake", "updown", "wave" };
	int n = argc > 1 ? atoi(argv[1]) : 200, min = argc > 2 ? atoi(argv[2]) : 95;
	int only = argc > 3 ? atoi(argv[3]) : -1;
	uint32_t rng = 0x2545f491u;
	int fail = 0;

	for (int k = 0; k < EI_MOTION_COUNT; k++) {
		if (strcmp(ei_classifier_inferencing_categories[k], name[k])) {
			printf("label %d is %s, expected %s\n", k,
			       ei_classifier_inferencing_categories[k], name[k]);
			return 2;
		}
	}
	for (int m = 0; m < EI_MOTION_COUNT; m++) {
		int top[EI_MOTION_COUNT] = { 0 };
		double sum[EI_MOTION_COUNT] = { 0 }, anom = 0, lo = 1;

		if (only >= 0 && m != only)
			continue;
		for (int i = 0; i < n; i++) {
			ei_impulse_result_t r = {};
			signal_t sig;
			int t = 0;

			ei_motion_window(m, &rng, win);
			sig.total_length = EI_MOTION_LEN;
			sig.get_data = &get_data;
			if (run_classifier(&sig, &r, false) != EI_IMPULSE_OK) {
				printf("run_classifier failed\n");
				return 2;
			}
			for (int k = 0; k < EI_MOTION_COUNT; k++) {
				sum[k] += r.classification[k].value;
				if (r.classification[k].value > r.classification[t].value)
					t = k;
			}
			top[t]++;
			anom += r.anomaly;
			if (r.classification[m].value < lo)
				lo = r.classification[m].value;
		}
		int pct = top[m] * 100 / n;

		printf("%-6s: top %3d%% (idle %d snake %d updown %d wave %d), mean %.2f %.2f %.2f %.2f, "
		       "own min %.2f, anomaly %.2f %s\n", name[m], pct, top[0], top[1], top[2], top[3],
		       sum[0] / n, sum[1] / n, sum[2] / n, sum[3] / n, lo, anom / n,
		       pct >= min ? "PASS" : "FAIL");
		fail |= pct < min;
	}
	return fail;
}
