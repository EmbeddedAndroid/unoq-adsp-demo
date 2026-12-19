/*
 * Effect table, parameter checks and the brightness/contrast stage.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include "fx.h"

uint32_t fx_rand(struct fx_ctx *c)
{
	/* xorshift32; state never 0 */
	c->rng ^= c->rng << 13;
	c->rng ^= c->rng >> 17;
	c->rng ^= c->rng << 5;
	return c->rng;
}

void fx_params_default(struct zhex_params *p)
{
	memset(p, 0, sizeof(*p));
	p->effect = ZHEX_FX_AUTO;
	p->speed = 100;
	p->bright = ZHEX_LEVEL_MAX;
	p->contrast = 0;
	p->seed = 1;
	strcpy(p->expr, "sin(y/2-t*2+sin(x/3+t))");
	strcpy(p->text, "ZEPHYR ON HEXAGON");
	p->ei_input = ZHEX_EI_AUTO;
}

int fx_lookup(const char *name)
{
	for (int k = 0; k < ZHEX_FX_COUNT; k++) {
		if (strcmp(name, fx_effects[k].name) == 0) {
			return k;
		}
	}
	return -1;
}

static int terminated(const char *s, size_t n)
{
	return memchr(s, '\0', n) != NULL;
}

int fx_params_check(const struct zhex_params *p, struct fx_prog *prog, const char **why)
{
	if (p->effect >= ZHEX_FX_COUNT) {
		*why = "unknown effect";
		return ZHEX_REQ_EFFECT;
	}
	if (p->speed < ZHEX_SPEED_MIN || p->speed > ZHEX_SPEED_MAX) {
		*why = "speed out of range (10..400)";
		return ZHEX_REQ_SPEED;
	}
	if (p->bright < 1 || p->bright > ZHEX_LEVEL_MAX) {
		*why = "bright out of range (1..15)";
		return ZHEX_REQ_BRIGHT;
	}
	if (p->contrast > ZHEX_LEVEL_MAX) {
		*why = "contrast out of range (0..15)";
		return ZHEX_REQ_CONTRAST;
	}
	if (!terminated(p->text, sizeof(p->text))) {
		*why = "text not terminated";
		return ZHEX_REQ_TEXT;
	}
	if (!terminated(p->expr, sizeof(p->expr))) {
		*why = "formula not terminated";
		return ZHEX_REQ_EXPR;
	}
	if (p->ei_input >= ZHEX_EI_COUNT) {
		*why = "unknown ei input";
		return ZHEX_REQ_EI;
	}
	if (fx_compile(p->expr, prog)) {
		*why = prog->err;
		return ZHEX_REQ_EXPR;
	}
	*why = NULL;
	return ZHEX_REQ_OK;
}

void fx_post(const struct zhex_params *p, uint8_t *pix)
{
	for (unsigned int k = 0; k < ZHEX_NPIX; k++) {
		uint32_t v = pix[k] > ZHEX_LEVEL_MAX ? ZHEX_LEVEL_MAX : pix[k];

		if (v < p->contrast) {
			v = 0;
		}
		/* keep a lit LED lit at low brightness settings */
		pix[k] = (uint8_t)(v ? (v * p->bright + ZHEX_LEVEL_MAX - 1) / ZHEX_LEVEL_MAX : 0);
	}
}
