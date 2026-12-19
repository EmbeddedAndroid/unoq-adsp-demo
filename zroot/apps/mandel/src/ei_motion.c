/*
 * Synthetic motion windows, see ei_motion.h. The shapes were fitted to
 * what the model (public project 43) classifies, not recorded.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <math.h>
#include "ei_motion.h"

#define HZ	62.5f
#define G	9.81f
#define TWO_PI	6.2831853f

static uint32_t next(uint32_t *s)
{
	/* xorshift32; state never 0 */
	*s ^= *s << 13;
	*s ^= *s >> 17;
	*s ^= *s << 5;
	return *s;
}

/* uniform in [lo, hi) */
static float uni(uint32_t *s, float lo, float hi)
{
	return lo + (hi - lo) * (float)(next(s) >> 8) * (1.0f / 16777216.0f);
}

void ei_motion_window(unsigned int motion, uint32_t *rng, float *out)
{
	float f = 0, ax = 0, ay = 0, az = 0, px, py, pz, ox, oy;

	if (*rng == 0) {
		*rng = 1;
	}
	ox = uni(rng, -0.4f, 0.4f);
	oy = uni(rng, -0.4f, 0.4f);
	switch (motion) {
	case EI_MOTION_SNAKE:
		f = uni(rng, 2.2f, 2.8f);
		ax = uni(rng, 2.5f, 3.5f);
		ay = uni(rng, 2.5f, 3.5f);
		az = uni(rng, 0.2f, 0.4f);
		break;
	case EI_MOTION_UPDOWN:
		f = uni(rng, 1.3f, 1.7f);
		ax = uni(rng, 7.5f, 10.0f);
		az = uni(rng, 1.0f, 2.0f);
		break;
	case EI_MOTION_WAVE:
		f = uni(rng, 0.95f, 1.05f);
		ax = uni(rng, 5.5f, 6.5f);
		ay = uni(rng, 3.5f, 4.5f);
		break;
	default:
		break;
	}
	px = uni(rng, 0, TWO_PI);
	py = uni(rng, 0, TWO_PI);
	pz = uni(rng, 0, TWO_PI);
	for (int i = 0; i < EI_MOTION_SAMPLES; i++) {
		float w = TWO_PI * f * (float)i / HZ;
		float *v = &out[i * EI_MOTION_AXES];

		switch (motion) {
		case EI_MOTION_SNAKE:
			v[0] = ox + ax * sinf(2.0f * w + px);
			v[1] = oy + ay * sinf(w + py);
			v[2] = G + az * sinf(2.0f * w + pz);
			break;
		case EI_MOTION_UPDOWN:
			v[0] = ox + ax * sinf(w + px);
			v[1] = oy + 0.4f;
			v[2] = G + az * sinf(2.0f * w + pz);
			break;
		case EI_MOTION_WAVE:
			v[0] = ox + ax * sinf(w + px);
			v[1] = oy + ay * sinf(2.0f * w + py);
			v[2] = G;
			break;
		default:
			v[0] = ox;
			v[1] = oy;
			v[2] = G;
			break;
		}
		for (int a = 0; a < EI_MOTION_AXES; a++) {
			v[a] += uni(rng, -0.12f, 0.12f);
		}
	}
}
