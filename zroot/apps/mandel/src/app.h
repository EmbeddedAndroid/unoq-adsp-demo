/* SPDX-License-Identifier: Apache-2.0 */
#ifndef ZHEX_APP_H_
#define ZHEX_APP_H_

#include <stdbool.h>
#include <zhex_shm.h>
#include "fx.h"

struct app_stats {
	uint32_t frames;
	uint32_t last_us;
	uint32_t worst_us;
};

/* Check p and queue it for the next frame; ZHEX_REQ_OK or the failing field. */
int app_request(const struct zhex_params *p, const char **why);
/* The newest accepted parameters (queued or in force). */
void app_params(struct zhex_params *p);
void app_stats(struct app_stats *s);
/* Select the Mandelbrot kernel (enum fx_kernel) from the next frame on;
 * 0, or -1 with *why set if it is not in this build.
 */
int app_kernel_set(uint32_t k, const char **why);
uint32_t app_kernel(void);

/* Shell on the console ring (shell_ring.c) */
void app_shell_start(struct zhex_ctrl *ctl);
bool app_shell_input_pending(const struct zhex_ctrl *ctl);
void app_shell_kick(void);

/* "fx bench" (bench.c) */
struct shell;
int app_fx_bench(const struct shell *sh, size_t argc, char **argv);

#endif
