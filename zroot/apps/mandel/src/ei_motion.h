/*
 * Synthetic accelerometer windows for the Edge Impulse motion model, one
 * per class, drawn fresh each time (random phase, amplitude, rate and
 * noise) so successive inferences differ. Portable C for the host tests.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef ZHEX_EI_MOTION_H_
#define ZHEX_EI_MOTION_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the model's input: 2 s at 62.5 Hz, interleaved x, y, z in m/s^2 */
#define EI_MOTION_SAMPLES	125
#define EI_MOTION_AXES		3
#define EI_MOTION_LEN		(EI_MOTION_SAMPLES * EI_MOTION_AXES)

/* in the model's label order */
enum ei_motion { EI_MOTION_IDLE, EI_MOTION_SNAKE, EI_MOTION_UPDOWN, EI_MOTION_WAVE,
		 EI_MOTION_COUNT };

void ei_motion_window(unsigned int motion, uint32_t *rng, float *out);

#ifdef __cplusplus
}
#endif

#endif
