/*
 * Small effects for the 13x8 matrix: ramp test, rain, ripple, Game of
 * Life, scrolling text, Edge Impulse results, formula mode, fire and the
 * attract loop. The
 * panel reads best sparse and high contrast, so most effects keep the
 * background dark.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include "fx.h"

#define W ZHEX_W
#define H ZHEX_H

/* Shared by the effect in force; start() resets what it uses. */
static uint8_t field[ZHEX_NPIX];

static void field_fade(uint32_t dt_ms, uint32_t tau_ms)
{
	uint32_t k = dt_ms * 256U / tau_ms;

	k = k > 255U ? 255U : k;
	for (unsigned int n = 0; n < ZHEX_NPIX; n++) {
		field[n] = (uint8_t)((field[n] * (256U - k)) >> 8);
	}
}

static void field_out(uint8_t *pix)
{
	for (unsigned int n = 0; n < ZHEX_NPIX; n++) {
		pix[n] = field[n] >> 4;
	}
}

static uint32_t isqrt32(uint32_t v)
{
	uint32_t r = 0, bit = 1U << 30;

	while (bit > v) {
		bit >>= 2;
	}
	while (bit) {
		if (v >= r + bit) {
			v -= r + bit;
			r = (r >> 1) + bit;
		} else {
			r >>= 1;
		}
		bit >>= 2;
	}
	return r;
}

/*
 * Ramp test. Top half: the 16 host levels spread over 13 columns. Bottom
 * half: host levels 0, 2, .., 14 in columns 0..7, which the STM32 bridge
 * maps onto its eight driver levels 0..7 (v ? max(1, v >> 1) : 0).
 */
static void ramp_render(struct fx_ctx *c, uint8_t *pix)
{
	(void)c;
	for (unsigned int y = 0; y < H; y++) {
		for (unsigned int x = 0; x < W; x++) {
			uint8_t v;

			if (y < H / 2) {
				v = (uint8_t)((x * 15U + 6U) / 12U);
			} else {
				v = x < 8 ? (uint8_t)(2U * x) : 0;
			}
			pix[y * W + x] = v;
		}
	}
}

/* Rain: drops fall down the columns and leave a fading trail. */
#define DROPS 6
static struct {
	int32_t y_q8;
	uint16_t x, v;		/* v: rows per second, Q8 */
} drops[DROPS];

static void rain_start(struct fx_ctx *c)
{
	(void)c;
	memset(field, 0, sizeof(field));
	memset(drops, 0, sizeof(drops));
	for (int d = 0; d < DROPS; d++) {
		drops[d].y_q8 = -1;
	}
}

static void rain_render(struct fx_ctx *c, uint8_t *pix)
{
	field_fade(c->dt_ms, 260);
	for (int d = 0; d < DROPS; d++) {
		if (drops[d].y_q8 < 0) {
			/* about 4 new drops per second of effect time */
			if (fx_rand(c) % 1000U < c->dt_ms * 4U / DROPS) {
				drops[d].x = (uint16_t)(fx_rand(c) % W);
				drops[d].v = (uint16_t)((8U + fx_rand(c) % 10U) << 8);
				drops[d].y_q8 = 0;
			}
			continue;
		}
		drops[d].y_q8 += (int32_t)(drops[d].v * c->dt_ms / 1000U);
		int32_t y = drops[d].y_q8 >> 8;

		if (y >= (int32_t)H) {
			drops[d].y_q8 = -1;
			continue;
		}
		field[y * W + drops[d].x] = 255;
	}
	field_out(pix);
}

/* Ripple: rings spread from random points and fade as they grow. */
#define RINGS 3
#define RING_SPEED_Q8	(7 << 8)	/* LEDs per second */
#define RING_MAX_Q8	(14 << 8)
static struct {
	int32_t cx, cy, r;	/* Q8 LEDs, r < 0: idle */
} rings[RINGS];
static uint32_t ring_wait;

static void ripple_start(struct fx_ctx *c)
{
	(void)c;
	for (int k = 0; k < RINGS; k++) {
		rings[k].r = -1;
	}
	ring_wait = 0;
}

static void ripple_render(struct fx_ctx *c, uint8_t *pix)
{
	if (ring_wait <= c->dt_ms) {
		for (int k = 0; k < RINGS; k++) {
			if (rings[k].r < 0) {
				rings[k].cx = (int32_t)(fx_rand(c) % (W << 8));
				rings[k].cy = (int32_t)(fx_rand(c) % (H << 8));
				rings[k].r = 0;
				break;
			}
		}
		ring_wait = 700U + fx_rand(c) % 900U;
	} else {
		ring_wait -= c->dt_ms;
	}
	memset(pix, 0, ZHEX_NPIX);
	for (int k = 0; k < RINGS; k++) {
		if (rings[k].r < 0) {
			continue;
		}
		rings[k].r += (int32_t)(RING_SPEED_Q8 * c->dt_ms / 1000U);
		if (rings[k].r > RING_MAX_Q8) {
			rings[k].r = -1;
			continue;
		}
		/* amplitude falls off with the radius, 0..15 */
		int32_t amp = 15 * (RING_MAX_Q8 - rings[k].r) / RING_MAX_Q8;

		for (unsigned int y = 0; y < H; y++) {
			for (unsigned int x = 0; x < W; x++) {
				int32_t dx = (int32_t)(x << 8) + 128 - rings[k].cx;
				int32_t dy = (int32_t)(y << 8) + 128 - rings[k].cy;
				int32_t d = (int32_t)isqrt32((uint32_t)(dx * dx + dy * dy));
				int32_t off = d - rings[k].r;

				off = off < 0 ? -off : off;
				/* ring 1.2 LEDs wide */
				if (off < 307) {
					int32_t v = amp * (307 - off) / 307;

					if (v > pix[y * W + x]) {
						pix[y * W + x] = (uint8_t)v;
					}
				}
			}
		}
	}
}

/* Game of Life on a 13x8 torus; dead cells fade out. */
#define LIFE_STEP_MS	180U
#define LIFE_MAX_GEN	250U
static uint8_t cells[ZHEX_NPIX];
static uint32_t life_hist[4], life_gen, life_acc;

static void life_seed(struct fx_ctx *c)
{
	for (unsigned int n = 0; n < ZHEX_NPIX; n++) {
		cells[n] = (fx_rand(c) % 100U) < 28U;
	}
	memset(life_hist, 0, sizeof(life_hist));
	life_gen = 0;
}

static void life_start(struct fx_ctx *c)
{
	memset(field, 0, sizeof(field));
	life_acc = 0;
	life_seed(c);
}

static uint32_t life_hash(void)
{
	uint32_t h = 2166136261U;

	for (unsigned int n = 0; n < ZHEX_NPIX; n++) {
		h = (h ^ cells[n]) * 16777619U;
	}
	return h;
}

static void life_step(struct fx_ctx *c)
{
	uint8_t next[ZHEX_NPIX];
	uint32_t pop = 0, h;

	for (unsigned int y = 0; y < H; y++) {
		for (unsigned int x = 0; x < W; x++) {
			unsigned int nb = 0;

			for (int dy = -1; dy <= 1; dy++) {
				for (int dx = -1; dx <= 1; dx++) {
					if (dx || dy) {
						nb += cells[((y + H + dy) % H) * W + (x + W + dx) % W];
					}
				}
			}
			next[y * W + x] = nb == 3 || (nb == 2 && cells[y * W + x]);
			pop += next[y * W + x];
		}
	}
	memcpy(cells, next, sizeof(cells));
	h = life_hash();
	/* reseed when it dies out, settles into a cycle of up to 4, or runs long */
	if (pop == 0 || h == life_hist[0] || h == life_hist[1] || h == life_hist[2] ||
	    h == life_hist[3] || ++life_gen > LIFE_MAX_GEN) {
		life_seed(c);
		return;
	}
	memmove(&life_hist[1], &life_hist[0], 3 * sizeof(life_hist[0]));
	life_hist[0] = h;
}

static void life_render(struct fx_ctx *c, uint8_t *pix)
{
	life_acc += c->dt_ms;
	if (life_acc >= LIFE_STEP_MS) {
		life_acc = life_acc >= 2 * LIFE_STEP_MS ? 0 : life_acc - LIFE_STEP_MS;
		life_step(c);
		for (unsigned int n = 0; n < ZHEX_NPIX; n++) {
			/* trail: a cell that just died starts dim and fades */
			field[n] = cells[n] ? 255 : (field[n] == 255 ? 80 : field[n]);
		}
	}
	for (unsigned int n = 0; n < ZHEX_NPIX; n++) {
		if (!cells[n] && field[n]) {
			uint32_t f = field[n] * (1024U - c->dt_ms * 1024U / 500U) / 1024U;

			field[n] = (uint8_t)(c->dt_ms >= 500U ? 0 : f);
		}
	}
	field_out(pix);
}

/* Scrolling text, 5x7 glyphs, columns LSB at the top. */
static const uint8_t font[][5] = {
	{ 0x00, 0x00, 0x00, 0x00, 0x00 },	/* space */
	{ 0x00, 0x00, 0x5f, 0x00, 0x00 },	/* ! */
	{ 0x00, 0x00, 0x07, 0x00, 0x00 },	/* ' */
	{ 0x00, 0x50, 0x30, 0x00, 0x00 },	/* , */
	{ 0x08, 0x08, 0x08, 0x08, 0x08 },	/* - */
	{ 0x00, 0x60, 0x60, 0x00, 0x00 },	/* . */
	{ 0x00, 0x36, 0x36, 0x00, 0x00 },	/* : */
	{ 0x02, 0x01, 0x51, 0x09, 0x06 },	/* ? */
	{ 0x3e, 0x51, 0x49, 0x45, 0x3e },	/* 0 */
	{ 0x00, 0x42, 0x7f, 0x40, 0x00 },
	{ 0x42, 0x61, 0x51, 0x49, 0x46 },
	{ 0x21, 0x41, 0x45, 0x4b, 0x31 },
	{ 0x18, 0x14, 0x12, 0x7f, 0x10 },
	{ 0x27, 0x45, 0x45, 0x45, 0x39 },
	{ 0x3c, 0x4a, 0x49, 0x49, 0x30 },
	{ 0x01, 0x71, 0x09, 0x05, 0x03 },
	{ 0x36, 0x49, 0x49, 0x49, 0x36 },
	{ 0x06, 0x49, 0x49, 0x29, 0x1e },	/* 9 */
	{ 0x7e, 0x11, 0x11, 0x11, 0x7e },	/* A */
	{ 0x7f, 0x49, 0x49, 0x49, 0x36 },
	{ 0x3e, 0x41, 0x41, 0x41, 0x22 },
	{ 0x7f, 0x41, 0x41, 0x22, 0x1c },
	{ 0x7f, 0x49, 0x49, 0x49, 0x41 },
	{ 0x7f, 0x09, 0x09, 0x09, 0x01 },
	{ 0x3e, 0x41, 0x49, 0x49, 0x7a },
	{ 0x7f, 0x08, 0x08, 0x08, 0x7f },
	{ 0x00, 0x41, 0x7f, 0x41, 0x00 },
	{ 0x20, 0x40, 0x41, 0x3f, 0x01 },
	{ 0x7f, 0x08, 0x14, 0x22, 0x41 },
	{ 0x7f, 0x40, 0x40, 0x40, 0x40 },
	{ 0x7f, 0x02, 0x0c, 0x02, 0x7f },
	{ 0x7f, 0x04, 0x08, 0x10, 0x7f },
	{ 0x3e, 0x41, 0x41, 0x41, 0x3e },
	{ 0x7f, 0x09, 0x09, 0x09, 0x06 },
	{ 0x3e, 0x41, 0x51, 0x21, 0x5e },
	{ 0x7f, 0x09, 0x19, 0x29, 0x46 },
	{ 0x46, 0x49, 0x49, 0x49, 0x31 },
	{ 0x01, 0x01, 0x7f, 0x01, 0x01 },
	{ 0x3f, 0x40, 0x40, 0x40, 0x3f },
	{ 0x1f, 0x20, 0x40, 0x20, 0x1f },
	{ 0x3f, 0x40, 0x38, 0x40, 0x3f },
	{ 0x63, 0x14, 0x08, 0x14, 0x63 },
	{ 0x07, 0x08, 0x70, 0x08, 0x07 },
	{ 0x61, 0x51, 0x49, 0x45, 0x43 },	/* Z */
};

static const uint8_t *glyph(char ch)
{
	static const char punct[] = " !',-.:?";
	const char *q;

	if (ch >= 'a' && ch <= 'z') {
		ch = (char)(ch - 'a' + 'A');
	}
	if (ch >= '0' && ch <= '9') {
		return font[8 + ch - '0'];
	}
	if (ch >= 'A' && ch <= 'Z') {
		return font[18 + ch - 'A'];
	}
	q = ch ? strchr(punct, ch) : NULL;
	return font[q ? q - punct : 7];	/* anything else shows as '?' */
}

#define TEXT_COL_MS 90U

/* Effect time of one pass of s: the text, then one blank screen. */
static uint32_t text_pass_ms(const char *s)
{
	return ((uint32_t)strlen(s) * 6U + W) * TEXT_COL_MS;
}

static void text_draw(const char *s, uint32_t t_ms, uint8_t *pix)
{
	uint32_t len = (uint32_t)strlen(s);
	uint32_t span = len * 6U + W;
	uint32_t off = (t_ms / TEXT_COL_MS) % span;

	memset(pix, 0, ZHEX_NPIX);
	for (unsigned int x = 0; x < W; x++) {
		/* column x shows text column (off + x - W): enters from the right */
		int32_t col = (int32_t)((off + x) % span) - (int32_t)W;

		if (col < 0 || (uint32_t)col >= len * 6U || col % 6 == 5) {
			continue;
		}
		uint8_t bits = glyph(s[col / 6])[col % 6];

		for (unsigned int y = 0; y < 7; y++) {
			if (bits & (1U << y)) {
				pix[y * W + x] = 15;
			}
		}
	}
}

static void text_render(struct fx_ctx *c, uint8_t *pix)
{
	text_draw(c->p->text, c->t_ms, pix);
}

/*
 * Edge Impulse: one pass of a banner, then a dashboard of the newest
 * inference: the top class initial (columns 0..4), the inference number
 * in binary below it (row 7, low bit right) and one score bar per class
 * (columns 6, 8, 10, 12: idle, snake, updown, wave; the top class bright).
 * Results come from the classifier thread through a sequence lock; ones
 * from before the effect started are not shown.
 */
#define EI_BANNER	"EI ON DSP"
#define EI_DIM		6U
#define EI_BASE		2U
static struct fx_ei_result ei_pub;
static uint32_t ei_pub_seq, ei_drawn, ei_seen;
static struct fx_ei_result ei_cur;

void fx_ei_publish(const struct fx_ei_result *r)
{
	uint32_t s = __atomic_load_n(&ei_pub_seq, __ATOMIC_RELAXED);

	__atomic_store_n(&ei_pub_seq, s + 1U, __ATOMIC_RELAXED);
	__atomic_thread_fence(__ATOMIC_RELEASE);
	ei_pub = *r;
	__atomic_store_n(&ei_pub_seq, s + 2U, __ATOMIC_RELEASE);
}

uint32_t fx_ei_drawn(void)
{
	return __atomic_load_n(&ei_drawn, __ATOMIC_RELAXED);
}

static void ei_take(void)
{
	struct fx_ei_result r;
	uint32_t s = __atomic_load_n(&ei_pub_seq, __ATOMIC_ACQUIRE);

	if ((s & 1U) || s == ei_seen) {
		return;
	}
	r = ei_pub;
	__atomic_thread_fence(__ATOMIC_ACQUIRE);
	if (__atomic_load_n(&ei_pub_seq, __ATOMIC_RELAXED) != s) {
		return;		/* rewritten meanwhile: next frame */
	}
	ei_seen = s;
	if (r.top < FX_EI_CLASSES) {
		ei_cur = r;
	}
}

static void ei_start(struct fx_ctx *c)
{
	(void)c;
	memset(&ei_cur, 0, sizeof(ei_cur));
	ei_seen = __atomic_load_n(&ei_pub_seq, __ATOMIC_ACQUIRE) & ~1U;
}

static void ei_dashboard(const struct fx_ei_result *r, uint8_t *pix)
{
	memset(pix, 0, ZHEX_NPIX);
	if (r->n) {
		const uint8_t *g = glyph("ISUW"[r->top]);

		for (unsigned int x = 0; x < 5; x++) {
			for (unsigned int y = 0; y < 7; y++) {
				if (g[x] & (1U << y)) {
					pix[y * W + x] = 15;
				}
			}
			if (r->n & (1U << (4 - x))) {
				pix[(H - 1) * W + x] = EI_DIM;
			}
		}
	}
	for (unsigned int k = 0; k < FX_EI_CLASSES; k++) {
		unsigned int x = 6 + 2 * k;
		unsigned int h = r->n ? (r->pct[k] * H + 50U) / 100U : 0;

		h = h > H ? H : h;
		uint8_t v = r->n && k == r->top ? 15 : EI_DIM;

		if (h == 0) {
			pix[(H - 1) * W + x] = EI_BASE;
		}
		for (unsigned int y = H - h; y < H; y++) {
			pix[y * W + x] = v;
		}
	}
}

static void ei_render(struct fx_ctx *c, uint8_t *pix)
{
	__atomic_store_n(&ei_drawn, ei_drawn + 1U, __ATOMIC_RELAXED);
	ei_take();
	if (c->t_ms < text_pass_ms(EI_BANNER)) {
		text_draw(EI_BANNER, c->t_ms, pix);
		return;
	}
	ei_dashboard(&ei_cur, pix);
	c->compute_hint = ei_cur.n;
}

static void expr_render(struct fx_ctx *c, uint8_t *pix)
{
	int32_t t = (int32_t)(((int64_t)c->t_ms * FX_ONE) / 1000);

	for (int32_t y = 0; y < (int32_t)H; y++) {
		for (int32_t x = 0; x < (int32_t)W; x++) {
			int32_t i = y * (int32_t)W + x;
			int64_t v = fx_eval(c->prog, t, i, x, y, &c->rng);

			v = v < 0 ? -v : v;
			v = v > FX_ONE ? FX_ONE : v;
			pix[i] = (uint8_t)((v * 15 + FX_ONE / 2) >> 16);
		}
	}
}

/*
 * Fire: heat rises from a flickering hidden row below the panel, spreads
 * a little sideways and cools on the way up, so flames lick from the
 * bottom and the top rows stay mostly dark.
 */
#define FIRE_STEP_MS	45U
static uint8_t heat[(H + 1) * W];
static uint32_t fire_acc;

static void fire_start(struct fx_ctx *c)
{
	(void)c;
	memset(heat, 0, sizeof(heat));
	fire_acc = FIRE_STEP_MS;
}

static void fire_step(struct fx_ctx *c)
{
	for (unsigned int x = 0; x < W; x++) {
		uint32_t r = fx_rand(c) % 100U;

		/* source row: mostly hot, sometimes a cold gap */
		heat[H * W + x] = (uint8_t)(r < 20U ? 40U + r : 190U + fx_rand(c) % 66U);
	}
	for (unsigned int y = 0; y < H; y++) {
		for (unsigned int x = 0; x < W; x++) {
			const uint8_t *b = &heat[(y + 1) * W];
			uint32_t l = x ? b[x - 1] : b[x], rr = x + 1 < W ? b[x + 1] : b[x];
			uint32_t s = (l + 2U * b[x] + rr) / 4U;
			uint32_t cool = 14U + fx_rand(c) % 26U;

			heat[y * W + x] = (uint8_t)(s > cool ? s - cool : 0);
		}
	}
}

static void fire_render(struct fx_ctx *c, uint8_t *pix)
{
	fire_acc += c->dt_ms;
	while (fire_acc >= FIRE_STEP_MS) {
		fire_acc -= FIRE_STEP_MS;
		fire_step(c);
		if (fire_acc > 4U * FIRE_STEP_MS) {
			fire_acc = 0;
		}
	}
	for (unsigned int n = 0; n < ZHEX_NPIX; n++) {
		/* steep curve: dim embers off, hot core full */
		uint32_t h = heat[n];

		pix[n] = (uint8_t)(h < 60U ? 0 : (h - 60U) * 15U / 195U);
	}
}

/*
 * Attract loop: the readable effects in turn. Text runs one full pass of
 * the banner (as it is now: it may change mid-pass), the others a fixed
 * effect time each.
 */
#define AUTO_MS		12000U
#define AUTO_N		(sizeof(auto_list) / sizeof(auto_list[0]))
static const uint8_t auto_list[] = {
	ZHEX_FX_TEXT, ZHEX_FX_FIRE, ZHEX_FX_RIPPLE, ZHEX_FX_LIFE, ZHEX_FX_RAIN,
};
static uint32_t auto_idx;

static uint32_t auto_len(const struct fx_ctx *c)
{
	return auto_list[auto_idx] == ZHEX_FX_TEXT ? text_pass_ms(c->p->text) : AUTO_MS;
}

static void auto_enter(struct fx_ctx *c, uint32_t idx)
{
	const struct fx_effect *e = &fx_effects[auto_list[idx]];

	auto_idx = idx;
	c->t_ms = 0;
	c->frame = 0;
	if (e->start) {
		e->start(c);
	}
}

static void auto_start(struct fx_ctx *c)
{
	auto_enter(c, 0);
}

static void auto_render(struct fx_ctx *c, uint8_t *pix)
{
	if (c->t_ms >= auto_len(c)) {
		auto_enter(c, (auto_idx + 1U) % (uint32_t)AUTO_N);
	}
	c->shown = auto_list[auto_idx];
	fx_effects[auto_list[auto_idx]].render(c, pix);
}

const struct fx_effect fx_effects[ZHEX_FX_COUNT] = {
	[ZHEX_FX_MANDEL] = { "mandel", "Mandelbrot deep zoom (the heavy compute scene)",
			     fx_mandel_start, fx_mandel_render, 0 },
	[ZHEX_FX_RAMP] = { "ramp", "brightness test: top 16 host levels, bottom driver levels 0..7",
			   NULL, ramp_render, 1 },
	[ZHEX_FX_RAIN] = { "rain", "falling drops with fading trails", rain_start, rain_render, 0 },
	[ZHEX_FX_RIPPLE] = { "ripple", "rings spreading from random points", ripple_start,
			     ripple_render, 0 },
	[ZHEX_FX_LIFE] = { "life", "Game of Life on a torus, dead cells fade", life_start,
			   life_render, 0 },
	[ZHEX_FX_TEXT] = { "text", "scrolling text (fx text \"...\")", NULL, text_render, 0 },
	[ZHEX_FX_EXPR] = { "expr", "formula f(t,i,x,y), |f| = brightness (fx expr \"...\")", NULL,
			   expr_render, 0 },
	[ZHEX_FX_FIRE] = { "fire", "flames rising from the bottom row", fire_start, fire_render, 0 },
	[ZHEX_FX_SPECTRUM] = { "spectrum", "FFT of a synthesized chord and chirp, 13 bands",
			       fx_spectrum_start, fx_spectrum_render, 0 },
	[ZHEX_FX_EI] = { "ei", "Edge Impulse motion classifier (fx ei idle|snake|updown|wave|random|auto)",
			 ei_start, ei_render, 0 },
	[ZHEX_FX_AUTO] = { "auto", "attract loop: text, fire, ripple, life, rain", auto_start,
			   auto_render, 0 },
};
