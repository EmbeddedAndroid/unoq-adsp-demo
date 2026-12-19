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

/* Shell on the console ring (shell_ring.c) */
void app_shell_start(struct zhex_ctrl *ctl);
bool app_shell_input_pending(const struct zhex_ctrl *ctl);
void app_shell_kick(void);

#endif
