/*
 * Edge Impulse continuous motion recognition (public project 43) for the
 * ei effect. While the effect is on the panel, classify a fresh synthetic
 * window (ei_motion.c) of the motion picked with "fx ei <input>" every
 * 2 s, publish the scores for the panel and log them on the console. Runs
 * below the frame loop so frames keep their pace.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "edge-impulse-sdk/classifier/ei_run_classifier.h"

extern "C" {
#include "app.h"
#include "ei_motion.h"
}

/* The SDK's Zephyr port reads a UART in ei_getchar; there is none here. */
const struct device *uart;

void ei_printf(const char *format, ...)
{
	static char buf[256];
	va_list ap;

	va_start(ap, format);
	vsnprintf(buf, sizeof(buf), format, ap);
	va_end(ap);
	printk("%s", buf);
}

void ei_printf_float(float f)
{
	ei_printf("%f", (double)f);
}

static_assert(EI_MOTION_LEN == EI_CLASSIFIER_DSP_INPUT_FRAME_SIZE, "window size");
static_assert(EI_MOTION_COUNT == EI_CLASSIFIER_LABEL_COUNT && FX_EI_CLASSES == EI_MOTION_COUNT,
	      "label count");
static_assert((int)ZHEX_EI_IDLE == (int)EI_MOTION_IDLE &&
	      (int)ZHEX_EI_SNAKE == (int)EI_MOTION_SNAKE &&
	      (int)ZHEX_EI_UPDOWN == (int)EI_MOTION_UPDOWN &&
	      (int)ZHEX_EI_WAVE == (int)EI_MOTION_WAVE, "ei inputs follow the label order");

#define EI_PERIOD_MS	2000
#define EI_POLL_MS	100

#define EI_NAME(id, name) name,
static const char *const input_names[] = { ZHEX_EI_LIST(EI_NAME) };
#undef EI_NAME

static float win[EI_MOTION_LEN];

static int get_data(size_t offset, size_t length, float *dst)
{
	memcpy(dst, win + offset, length * sizeof(float));
	return 0;
}

static void classify(uint32_t n, unsigned int motion, unsigned int sel, uint32_t *rng)
{
	ei_impulse_result_t r = {};
	struct fx_ei_result out = {};
	signal_t sig;
	char line[192];
	int top = 0;

	ei_motion_window(motion, rng, win);
	sig.total_length = EI_MOTION_LEN;
	sig.get_data = &get_data;
	uint32_t c0 = k_cycle_get_32();
	EI_IMPULSE_ERROR e = run_classifier(&sig, &r, false);
	uint32_t us = k_cyc_to_us_floor32(k_cycle_get_32() - c0);

	if (e != EI_IMPULSE_OK) {
		printk("zhex ei: #%u run_classifier error %d\n", n, (int)e);
		return;
	}
	for (int i = 1; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
		if (r.classification[i].value > r.classification[top].value) {
			top = i;
		}
	}
	for (int i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
		out.pct[i] = (uint8_t)(r.classification[i].value * 100.0f + 0.5f);
	}
	snprintf(line, sizeof(line),
		 "zhex ei: #%u input %s%s%s%s: %s %.2f %s %.2f %s %.2f %s %.2f, anomaly %.2f -> %s, %u us",
		 n, input_names[motion], sel != motion ? " (" : "",
		 sel != motion ? input_names[sel] : "", sel != motion ? ")" : "",
		 r.classification[0].label, (double)r.classification[0].value,
		 r.classification[1].label, (double)r.classification[1].value,
		 r.classification[2].label, (double)r.classification[2].value,
		 r.classification[3].label, (double)r.classification[3].value,
		 (double)r.anomaly, r.classification[top].label, us);
	out.n = n;
	out.input = (uint8_t)motion;
	out.top = (uint8_t)top;
	fx_ei_publish(&out);
	printk("%s\n", line);
}

static void ei_main(void *, void *, void *)
{
	uint32_t drawn = fx_ei_drawn(), n = 0, rng = 0, turn = 0;
	unsigned int last = ZHEX_EI_COUNT;
	int64_t next = 0;

	printk("zhex ei: model \"%s\" project %d deploy v%d, %d labels, %s\n",
	       EI_CLASSIFIER_PROJECT_NAME, EI_CLASSIFIER_PROJECT_ID,
	       EI_CLASSIFIER_PROJECT_DEPLOY_VERSION, EI_CLASSIFIER_LABEL_COUNT,
	       EI_CLASSIFIER_COMPILED ? "EON compiled" : "TFLM interpreter");
	for (;;) {
		struct zhex_params p;
		uint32_t d;

		k_msleep(EI_POLL_MS);
		d = fx_ei_drawn();
		if (d == drawn) {
			next = 0;	/* off the panel: classify at once when it is back */
			continue;
		}
		drawn = d;
		app_params(&p);
		if (p.effect != ZHEX_FX_EI) {
			next = 0;	/* another effect is picked: do not start one more */
			continue;
		}
		if (p.ei_input == last && k_uptime_get() < next) {
			continue;
		}
		last = p.ei_input;
		next = k_uptime_get() + EI_PERIOD_MS;
		if (rng == 0) {
			rng = k_cycle_get_32() | 1U;
		}

		unsigned int motion = last;

		if (last == ZHEX_EI_RANDOM) {
			rng ^= rng << 13;
			rng ^= rng >> 17;
			rng ^= rng << 5;
			motion = rng % EI_MOTION_COUNT;
		} else if (last == ZHEX_EI_AUTO) {
			motion = turn++ % EI_MOTION_COUNT;
		}
		classify(++n, motion, last, &rng);
	}
}

/* main (the frame loop) runs at priority 0 */
K_THREAD_DEFINE(zhex_ei, 65536, ei_main, NULL, NULL, NULL, 5, 0, 0);

/*
 * The bench workload shares this translation unit: the Edge Impulse SDK
 * defines functions in its headers, so a second unit that includes
 * ei_run_classifier.h fails to link.
 */
#include "zhex_bench_ei.cpp"
