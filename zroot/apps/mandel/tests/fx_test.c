/*
 * Host unit test for the effect code (fx*.c): formula compiler and
 * evaluator including the failure paths, parameter checks, the post
 * stage, every effect rendered for a while within 0..15, the ei dashboard,
 * the ei motion windows and the Mandelbrot kernel selection (a C-only
 * build: "fx mojo" must be refused).
 *   cc -O2 -Wall -I../../../../shared -I../src -o fx_test fx_test.c ../src/fx*.c \
 *      ../src/ei_motion.c -lm
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fx.h"
#include "ei_motion.h"

static int fails, checks;

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
	printf(__VA_ARGS__); printf("\n"); } } while (0)

static double ev(const char *s, double t, int x, int y)
{
	struct fx_prog p;
	uint32_t rng = 1;

	if (fx_compile(s, &p)) {
		printf("compile \"%s\": %s at %d\n", s, p.err, p.err_pos);
		return 1e9;
	}
	return fx_eval(&p, (int32_t)(t * FX_ONE), y * ZHEX_W + x, x, y, &rng) / (double)FX_ONE;
}

static void near(const char *s, double want, double tol)
{
	double got = ev(s, 0.5, 3, 2);

	CHECK(got >= want - tol && got <= want + tol, "\"%s\" = %f, want %f", s, got, want);
}

static void bad(const char *s, const char *msg)
{
	struct fx_prog p;
	int rc = fx_compile(s, &p);

	CHECK(rc == -1 && p.err && strstr(p.err, msg) && p.n == 0,
	      "\"%.40s\" should fail with \"%s\", got rc %d err %s", s, msg, rc, p.err ? p.err : "-");
}

static void test_expr(void)
{
	near("1+2*3", 7, 1e-4);
	near("(1+2)*3", 9, 1e-4);
	near("-2*-3", 6, 1e-4);
	near("10%3", 1, 1e-4);
	near("-7%3", -1, 1e-4);
	near("7/2", 3.5, 1e-4);
	near("1/0", 0, 0);
	near("5%0", 0, 0);
	near("0.25+.5", 0.75, 1e-4);
	near("t", 0.5, 1e-4);
	near("x", 3, 0);
	near("y", 2, 0);
	near("i", 2 * 13 + 3, 0);
	near("x<y?1:0", 0, 0);
	near("x>y?1:0", 1, 0);
	near("x>y?y>9?5:6:7", 6, 0);
	near("x==3&&y==2", 1, 0);
	near("x===3", 1, 0);
	near("x!==3||7", 7, 0);
	near("!x", 0, 0);
	near("~0", -1, 0);
	near("5&3", 1, 0);
	near("5|3", 7, 0);
	near("5^3", 6, 0);
	near("1+2<4", 1, 0);
	near("sin(PI/2)", 1, 2e-3);
	near("sin(-PI/2)", -1, 2e-3);
	near("sin(PI/6)", 0.5, 2e-3);
	near("sin(100)", -0.50637, 3e-3);
	near("cos(0)", 1, 2e-3);
	near("cos(PI)", -1, 2e-3);
	near("Math.sin(0)", 0, 1e-4);
	near("tan(PI/4)", 1, 5e-3);
	near("abs(-3.5)", 3.5, 1e-4);
	near("sqrt(16)", 4, 1e-3);
	near("sqrt(-1)", 0, 0);
	near("floor(-1.5)", -2, 0);
	near("ceil(1.2)", 2, 0);
	near("round(2.5)", 3, 0);
	near("sign(-4)", -1, 0);
	near("min(2,3)", 2, 0);
	near("max(2,3)", 3, 0);
	near("hypot(3,4)", 5, 1e-3);
	near("atan2(1,1)", 0.785398, 6e-3);
	near("atan2(1,-1)", 2.356194, 6e-3);
	near("atan2(-1,-1)", -2.356194, 6e-3);
	near("pow(2,3)", 8, 1e-4);
	near("pow(2,-1)", 0.5, 1e-4);
	near("30000*30000", 32768, 1);		/* saturates */
	near("-30000*30000", -32768, 1);
	near("sin(t-hypot(x-6,y-3.5))", 0, 2);	/* compiles and runs */

	double r1 = ev("random()", 0, 0, 0);

	CHECK(r1 >= 0 && r1 < 1, "random() = %f", r1);

	bad("", "unexpected end");
	bad("1+", "unexpected end");
	bad("(1", "expected )");
	bad("1)", "unexpected character");
	bad("foo(1)", "unknown name");
	bad("sin 1", "expected (");
	bad("min(1)", "expected ,");
	bad("2**3", "** is not supported");
	bad("99999", "number too large");
	bad("1.2.3", "bad number");
	bad("x$y", "unexpected character");
	bad("1?2", "expected :");

	char deep[200] = "";

	for (int k = 0; k < 40; k++) {
		strcat(deep, "(");
	}
	strcat(deep, "1");
	for (int k = 0; k < 40; k++) {
		strcat(deep, ")");
	}
	bad(deep, "too deep");
	/* right-nested additions grow the stack, not the nesting */
	strcpy(deep, "");
	for (int k = 0; k < 20; k++) {
		strcat(deep, "1+(");
	}
	strcat(deep, "1");
	for (int k = 0; k < 20; k++) {
		strcat(deep, ")");
	}
	bad(deep, "too deep");
	char longf[400] = "";

	for (int k = 0; k < 90; k++) {
		strcat(longf, "1+");
	}
	strcat(longf, "1");
	bad(longf, "too long");

	/* a failed compile leaves nothing to run */
	struct fx_prog p;
	uint32_t rng = 1;

	fx_compile("1+", &p);
	CHECK(fx_eval(&p, 0, 0, 0, 0, &rng) == 0, "failed program evaluates to 0");
}

static void test_params(void)
{
	struct zhex_params d, p;
	struct fx_prog prog;
	const char *why;

	fx_params_default(&d);
	CHECK(fx_params_check(&d, &prog, &why) == ZHEX_REQ_OK, "defaults valid");
	CHECK(d.effect == ZHEX_FX_AUTO, "the attract loop is the default");

#define REJECT(field, val, code) do { p = d; p.field = val; \
	CHECK(fx_params_check(&p, &prog, &why) == code && why, #field " = " #val " rejected"); } while (0)
	REJECT(effect, ZHEX_FX_COUNT, ZHEX_REQ_EFFECT);
	REJECT(effect, 0xffffffffu, ZHEX_REQ_EFFECT);
	REJECT(speed, 9, ZHEX_REQ_SPEED);
	REJECT(speed, 401, ZHEX_REQ_SPEED);
	REJECT(bright, 0, ZHEX_REQ_BRIGHT);
	REJECT(bright, 16, ZHEX_REQ_BRIGHT);
	REJECT(contrast, 16, ZHEX_REQ_CONTRAST);
	REJECT(ei_input, ZHEX_EI_COUNT, ZHEX_REQ_EI);
	REJECT(ei_input, 0xffffffffu, ZHEX_REQ_EI);
	CHECK(d.ei_input == ZHEX_EI_AUTO, "ei cycles the motions by default");

	p = d;
	memset(p.text, 'A', sizeof(p.text));
	CHECK(fx_params_check(&p, &prog, &why) == ZHEX_REQ_TEXT, "unterminated text rejected");
	p = d;
	memset(p.expr, '1', sizeof(p.expr));
	CHECK(fx_params_check(&p, &prog, &why) == ZHEX_REQ_EXPR, "unterminated formula rejected");
	p = d;
	strcpy(p.expr, "sin(");
	CHECK(fx_params_check(&p, &prog, &why) == ZHEX_REQ_EXPR && strstr(why, "unexpected end"),
	      "bad formula rejected with the compiler's message");
	p = d;
	p.speed = 10;
	p.bright = 1;
	p.contrast = 15;
	p.effect = ZHEX_FX_EXPR;
	CHECK(fx_params_check(&p, &prog, &why) == ZHEX_REQ_OK, "range limits accepted");

	for (int k = 0; k < ZHEX_FX_COUNT; k++) {
		CHECK(fx_lookup(fx_effects[k].name) == k, "lookup %s", fx_effects[k].name);
	}
	CHECK(fx_lookup("nope") == -1, "unknown name");
}

static void test_post(void)
{
	struct zhex_params p;
	uint8_t pix[ZHEX_NPIX];

	fx_params_default(&p);
	for (int k = 0; k < ZHEX_NPIX; k++) {
		pix[k] = (uint8_t)(k % 16);
	}
	fx_post(&p, pix);
	for (int k = 0; k < ZHEX_NPIX; k++) {
		CHECK(pix[k] == k % 16, "bright 15 is the identity");
	}
	p.bright = 1;
	for (int k = 0; k < ZHEX_NPIX; k++) {
		pix[k] = (uint8_t)(k % 16);
	}
	fx_post(&p, pix);
	for (int k = 0; k < ZHEX_NPIX; k++) {
		CHECK(pix[k] == (k % 16 ? 1 : 0), "bright 1 keeps lit LEDs at 1");
	}
	p.bright = 15;
	p.contrast = 8;
	for (int k = 0; k < ZHEX_NPIX; k++) {
		pix[k] = (uint8_t)(k % 16);
	}
	fx_post(&p, pix);
	for (int k = 0; k < ZHEX_NPIX; k++) {
		CHECK(pix[k] == (k % 16 < 8 ? 0 : k % 16), "contrast 8");
	}
}

static void dump(const char *title, const uint8_t *pix)
{
	printf("%s\n", title);
	for (int y = 0; y < ZHEX_H; y++) {
		printf("  ");
		for (int x = 0; x < ZHEX_W; x++) {
			printf("%c", " .:-=+*%#@@@@@@@"[pix[y * ZHEX_W + x]]);
		}
		printf("\n");
	}
}

struct run_stats {
	int lit_min, lit_max, levels_max;
	long lit_sum;
	int changed, dark;
	int shown[ZHEX_FX_COUNT];	/* frames per effect on the panel */
	int seq[16], seq_at[16], nseq;	/* effect on the panel at each change */
	int dark_run_max;		/* longest run of dark frames */
};

static struct run_stats run(int effect, int frames, struct zhex_params *p, int dump_at)
{
	struct fx_ctx c = { 0 };
	struct fx_prog prog;
	uint8_t pix[ZHEX_NPIX], prev[ZHEX_NPIX];
	struct run_stats s = { ZHEX_NPIX, 0, 0, 0, 0, 0, { 0 }, { 0 }, { 0 }, 0, 0 };
	int dark_run = 0;
	const struct fx_effect *e = &fx_effects[effect];
	const char *why;

	p->effect = (uint32_t)effect;
	CHECK(fx_params_check(p, &prog, &why) == 0, "%s params", e->name);
	c.p = p;
	c.prog = &prog;
	c.speed = p->speed;
	c.rng = p->seed * 2654435761U + 1U;
	if (e->start) {
		e->start(&c);
	}
	memset(prev, 0, sizeof(prev));
	for (int f = 0; f < frames; f++) {
		int lit = 0, seen[16] = { 0 }, levels = 0;

		c.dt_ms = 40U * p->speed / 100U;
		c.t_ms += c.dt_ms;
		c.shown = (uint32_t)effect;
		e->render(&c, pix);
		s.shown[c.shown]++;
		if ((s.nseq == 0 || s.seq[s.nseq - 1] != (int)c.shown) && s.nseq < 16) {
			s.seq_at[s.nseq] = f;
			s.seq[s.nseq++] = (int)c.shown;
		}
		if (!e->raw) {
			fx_post(p, pix);
		}
		c.frame++;
		for (int k = 0; k < ZHEX_NPIX; k++) {
			CHECK(pix[k] <= 15, "%s frame %d pixel %d = %d", e->name, f, k, pix[k]);
			lit += pix[k] != 0;
			levels += !seen[pix[k] & 15]++;
		}
		s.changed += memcmp(prev, pix, sizeof(pix)) != 0;
		memcpy(prev, pix, sizeof(pix));
		s.lit_min = lit < s.lit_min ? lit : s.lit_min;
		s.lit_max = lit > s.lit_max ? lit : s.lit_max;
		s.levels_max = levels > s.levels_max ? levels : s.levels_max;
		s.lit_sum += lit;
		s.dark += lit == 0;
		dark_run = lit == 0 ? dark_run + 1 : 0;
		s.dark_run_max = dark_run > s.dark_run_max ? dark_run : s.dark_run_max;
		if (f == dump_at) {
			char t[64];

			snprintf(t, sizeof(t), "%s frame %d (%d lit, %d levels)", e->name, f, lit, levels);
			dump(t, pix);
		}
	}
	printf("%s: %d frames, lit %d..%d avg %ld, up to %d levels, %d changed, %d dark\n",
	       e->name, frames, s.lit_min, s.lit_max, s.lit_sum / frames, s.levels_max, s.changed,
	       s.dark);
	return s;
}

/* fire: the bottom row is lit most of the time, the top row rarely */
static void test_fire_shape(struct zhex_params *p)
{
	struct fx_ctx c = { 0 };
	uint8_t pix[ZHEX_NPIX];
	long bottom = 0, top = 0;

	p->effect = ZHEX_FX_FIRE;
	c.p = p;
	c.speed = 100;
	c.rng = 12345;
	fx_effects[ZHEX_FX_FIRE].start(&c);
	for (int f = 0; f < 1000; f++) {
		c.dt_ms = 40;
		c.t_ms += 40;
		fx_effects[ZHEX_FX_FIRE].render(&c, pix);
		for (int x = 0; x < ZHEX_W; x++) {
			bottom += pix[(ZHEX_H - 1) * ZHEX_W + x] != 0;
			top += pix[x] != 0;
		}
	}
	printf("fire: bottom row lit %ld%%, top row lit %ld%%\n", bottom * 100 / (1000 * ZHEX_W),
	       top * 100 / (1000 * ZHEX_W));
	CHECK(bottom > 6 * top && bottom > 1000 * ZHEX_W / 2, "fire burns from the bottom");
}

/*
 * spectrum: at t = 1 s the chord is Am (220, 262, 330 Hz: bands 1..3) and
 * the chirp is at 150 * 24^(1/6) = 254 Hz; at t = 5.9 s the chirp is near
 * 3.6 kHz (band 12). The strongest bin is reported in compute_hint.
 */
static void test_spectrum_peak(struct zhex_params *p)
{
	struct fx_ctx c = { 0 };
	uint8_t pix[ZHEX_NPIX];

	p->effect = ZHEX_FX_SPECTRUM;
	c.p = p;
	c.rng = 1;
	fx_spectrum_start(&c);
	c.t_ms = 1000;
	c.dt_ms = 40;
	fx_spectrum_render(&c, pix);
	dump("spectrum t=1.0 s", pix);
	CHECK(c.compute_hint >= 187 && c.compute_hint <= 375, "peak near the chord at 1 s (%u Hz)",
	      c.compute_hint);
	CHECK(pix[(ZHEX_H - 1) * ZHEX_W + 12] == 0, "top band quiet at 1 s");
	fx_spectrum_start(&c);
	c.t_ms = 5900;
	fx_spectrum_render(&c, pix);
	dump("spectrum t=5.9 s", pix);
	CHECK(c.compute_hint >= 3000 && c.compute_hint <= 3900, "chirp peak near 3.5 kHz at 5.9 s (%u Hz)",
	      c.compute_hint);
	CHECK(pix[(ZHEX_H - 1) * ZHEX_W + 12] != 0, "top band lit at 5.9 s");
}

/* Frame of the text effect showing s at effect time t_ms. */
static void text_at(const char *s, uint32_t t_ms, uint8_t *pix)
{
	struct zhex_params p;
	struct fx_ctx c = { 0 };

	fx_params_default(&p);
	strcpy(p.text, s);
	c.p = &p;
	c.t_ms = t_ms;
	fx_effects[ZHEX_FX_TEXT].render(&c, pix);
}

/* Expected dashboard: the letter, the counter row and four bars. */
static void dash_want(char letter, uint32_t n, const int *h, int top, uint8_t *want)
{
	if (letter) {
		/* one letter at text column 0 lands in panel columns 0..4 */
		text_at((char[]){ letter, 0 }, ZHEX_W * 90, want);
	} else {
		memset(want, 0, ZHEX_NPIX);
	}
	for (int x = 0; x < 5; x++) {
		if (n & (1U << (4 - x))) {
			want[(ZHEX_H - 1) * ZHEX_W + x] = 6;
		}
	}
	for (int k = 0; k < 4; k++) {
		int x = 6 + 2 * k;

		if (h[k] == 0) {
			want[(ZHEX_H - 1) * ZHEX_W + x] = 2;
		}
		for (int y = ZHEX_H - h[k]; y < ZHEX_H; y++) {
			want[y * ZHEX_W + x] = k == top ? 15 : 6;
		}
	}
}

static int frame_is(const char *what, const uint8_t *pix, const uint8_t *want)
{
	if (!memcmp(pix, want, ZHEX_NPIX)) {
		return 1;
	}
	printf("%s:\n", what);
	dump("got", pix);
	dump("want", want);
	return 0;
}

/*
 * ei: one pass of the banner; then the dashboard of the newest result, empty
 * until one arrives after the start; results from before the start and
 * ones with a bad class are not shown; bars round to 8 rows and clamp.
 */
static void test_ei(void)
{
	struct zhex_params p;
	struct fx_ctx c = { 0 };
	uint8_t pix[ZHEX_NPIX], want[ZHEX_NPIX];
	const struct fx_effect *e = &fx_effects[ZHEX_FX_EI];
	const uint32_t banner_ms = (9 * 6 + ZHEX_W) * 90;
	struct fx_ei_result stale = { 3, 0, 0, { 100, 0, 0, 0 } };
	struct fx_ei_result r1 = { 5, 3, 3, { 1, 2, 3, 94 } };
	struct fx_ei_result r2 = { 6, 1, 1, { 10, 60, 25, 5 } };
	struct fx_ei_result bad = { 7, 1, 4, { 0, 0, 0, 0 } };
	struct fx_ei_result big = { 8, 2, 2, { 0, 0, 200, 0 } };
	static const int h0[4] = { 0, 0, 0, 0 }, h1[4] = { 0, 0, 0, 8 }, h2[4] = { 1, 5, 2, 0 };
	int ok = 1, frames = 0;
	uint32_t d0;

	fx_params_default(&p);
	p.effect = ZHEX_FX_EI;
	c.p = &p;
	fx_ei_publish(&stale);
	e->start(&c);
	d0 = fx_ei_drawn();
	for (; c.t_ms < banner_ms; frames++) {
		c.compute_hint = 0;
		e->render(&c, pix);
		text_at("EI ON DSP", c.t_ms, want);
		ok &= c.compute_hint == 0 && (ok ? frame_is("ei banner", pix, want) : 1);
		c.t_ms += 40;
	}
	CHECK(ok, "ei: one pass of the banner first");
	e->render(&c, pix);
	frames++;
	dash_want(0, 0, h0, -1, want);
	CHECK(frame_is("ei empty", pix, want) && c.compute_hint == 0,
	      "ei: empty dashboard, not a result from before the start");

	fx_ei_publish(&r1);
	e->render(&c, pix);
	frames++;
	dash_want('W', 5, h1, 3, want);
	CHECK(frame_is("ei r1", pix, want) && c.compute_hint == 5, "ei: result 5, wave on top");

	fx_ei_publish(&r2);
	e->render(&c, pix);
	frames++;
	dash_want('S', 6, h2, 1, want);
	CHECK(frame_is("ei r2", pix, want) && c.compute_hint == 6,
	      "ei: newest result, bars rounded to rows");

	fx_ei_publish(&bad);
	e->render(&c, pix);
	frames++;
	CHECK(frame_is("ei bad", pix, want) && c.compute_hint == 6, "ei: a bad class is not shown");

	fx_ei_publish(&big);
	e->render(&c, pix);
	frames++;
	{
		static const int hb[4] = { 0, 0, 8, 0 };

		dash_want('U', 8, hb, 2, want);
	}
	CHECK(frame_is("ei big", pix, want), "ei: a score over 100 fills the bar, no more");
	CHECK(fx_ei_drawn() - d0 == (uint32_t)frames, "ei: drawn counter moves every frame");

	e->start(&c);
	c.t_ms = 40;
	e->render(&c, pix);
	text_at("EI ON DSP", 40, want);
	CHECK(frame_is("ei restart", pix, want), "ei: a restart shows the banner again");
}

/*
 * ei motion windows: finite, near 1 g, fresh each draw, idle still and the
 * moving ones moving. Their classes are checked with the model itself by
 * tools/ei-host-test.sh.
 */
static void test_ei_motion(void)
{
	float a[EI_MOTION_LEN], b[EI_MOTION_LEN];
	uint32_t rng = 1;

	for (int m = 0; m < EI_MOTION_COUNT; m++) {
		double sz = 0, var = 0, mean[3] = { 0 };
		int finite = 1;

		ei_motion_window((unsigned int)m, &rng, a);
		ei_motion_window((unsigned int)m, &rng, b);
		for (int i = 0; i < EI_MOTION_LEN; i++) {
			finite &= isfinite(a[i]) && fabsf(a[i]) < 40.0f;
			mean[i % 3] += a[i] / EI_MOTION_SAMPLES;
		}
		for (int i = 0; i < EI_MOTION_LEN; i++) {
			var += (a[i] - mean[i % 3]) * (a[i] - mean[i % 3]) / EI_MOTION_SAMPLES;
		}
		sz = mean[2];
		CHECK(finite, "motion %d: finite and in range", m);
		CHECK(sz > 8.5 && sz < 11.0, "motion %d: z near 1 g (%.2f)", m, sz);
		CHECK(memcmp(a, b, sizeof(a)) != 0, "motion %d: two draws differ", m);
		CHECK(m == EI_MOTION_IDLE ? var < 0.1 : var > 5.0, "motion %d: variance %.2f", m, var);
	}
	rng = 0;
	ei_motion_window(EI_MOTION_WAVE, &rng, a);
	CHECK(rng != 0 && isfinite(a[0]), "motion: a zero rng state is not kept");
}

static void test_effects(void)
{
	struct zhex_params p;
	struct run_stats s;

	fx_params_default(&p);
	s = run(ZHEX_FX_RAMP, 2, &p, 0);
	CHECK(s.levels_max == 15, "ramp: 13 levels on top, 8 below, 15 distinct (all but 7)");

	s = run(ZHEX_FX_RAIN, 1500, &p, 200);
	CHECK(s.lit_max > 0 && s.lit_sum / 1500 < ZHEX_NPIX / 3, "rain is sparse");
	s = run(ZHEX_FX_RIPPLE, 1500, &p, 60);
	CHECK(s.lit_max > 0 && s.lit_sum / 1500 < ZHEX_NPIX / 2, "ripple is sparse");
	s = run(ZHEX_FX_LIFE, 3000, &p, 100);
	CHECK(s.changed > 1000 && s.lit_max > 10, "life keeps evolving");

	strcpy(p.text, "HI 42");
	s = run(ZHEX_FX_TEXT, 300, &p, 300 * 40 / 90 / 2);
	CHECK(s.lit_max > 10 && s.lit_min == 0, "text scrolls through a blank gap");

	strcpy(p.expr, "sin(t-hypot(x-6,y-3.5))");
	s = run(ZHEX_FX_EXPR, 500, &p, 10);
	CHECK(s.changed > 400 && s.levels_max >= 8, "formula animates");

	/* Mandelbrot: a full dive, never a solid block */
	s = run(ZHEX_FX_MANDEL, 1300, &p, 1100);
	CHECK(s.lit_max < ZHEX_NPIX && s.levels_max >= 8, "Mandelbrot keeps contrast deep in the dive");
	run(ZHEX_FX_MANDEL, 1300, &p, 600);

	fx_params_default(&p);
	s = run(ZHEX_FX_FIRE, 1500, &p, 300);
	CHECK(s.changed > 1300 && s.lit_max > 10 && s.lit_sum / 1500 < ZHEX_NPIX / 2,
	      "fire flickers and stays below half the panel");
	run(ZHEX_FX_FIRE, 1500, &p, 301);
	test_fire_shape(&p);

	s = run(ZHEX_FX_SPECTRUM, 400, &p, 30);
	CHECK(s.changed > 300 && s.lit_max > 10 && s.lit_min > 0, "spectrum shows moving bars");
	run(ZHEX_FX_SPECTRUM, 400, &p, 130);
	test_spectrum_peak(&p);

	/* the dashboard is sparse; no classifier here, so it stays empty */
	fx_params_default(&p);
	s = run(ZHEX_FX_EI, 400, &p, 300);
	CHECK(s.lit_max > 10 && s.lit_max < ZHEX_NPIX / 2, "ei: banner, then the empty dashboard");
	test_ei();
	test_ei_motion();

	fx_params_default(&p);
	/* attract loop: segments in order, two rounds and more */
	s = run(ZHEX_FX_AUTO, 4000, &p, -1);
	{
		static const int want[] = { ZHEX_FX_TEXT, ZHEX_FX_FIRE, ZHEX_FX_RIPPLE,
					    ZHEX_FX_LIFE, ZHEX_FX_RAIN };
		int ok = s.nseq >= 11;

		for (int k = 0; k < s.nseq; k++) {
			ok &= s.seq[k] == want[k % 5];
		}
		CHECK(ok, "auto runs text, fire, ripple, life, rain in turn (%d changes)", s.nseq);
		/* fire is the second segment: 12 s of effect time at 40 ms frames */
		CHECK(s.nseq >= 3 && s.seq_at[2] - s.seq_at[1] == 12000 / 40,
		      "auto: fire runs 12 s (%d frames)", s.nseq >= 3 ? s.seq_at[2] - s.seq_at[1] : -1);
		CHECK(s.shown[ZHEX_FX_AUTO] == 0 && s.shown[ZHEX_FX_MANDEL] == 0,
		      "auto never shows itself or Mandelbrot");
		printf("auto: longest dark run %d frames\n", s.dark_run_max);
		CHECK(s.dark_run_max <= 75, "auto is never dark for more than 3 s (%d frames)",
		      s.dark_run_max);
	}

	p.speed = 400;
	s = run(ZHEX_FX_MANDEL, 400, &p, 399);
	p.speed = 10;
	s = run(ZHEX_FX_RAIN, 400, &p, -1);
}

static void test_kernels(void)
{
	const char *why = "unset";

	CHECK(fx_kernel_lookup("c") == FX_KERNEL_C && fx_kernel_lookup("mojo") == FX_KERNEL_MOJO,
	      "kernel names");
	CHECK(fx_kernel_lookup("C") == -1 && fx_kernel_lookup("") == -1 &&
	      fx_kernel_lookup("mojox") == -1, "unknown kernel names refused");
	CHECK(fx_kernel_check(FX_KERNEL_C, &why) == 0 && why == NULL, "C kernel always built");
	CHECK(fx_kernel_check(FX_KERNEL_COUNT, &why) == -1 && why && strstr(why, "unknown"),
	      "kernel index out of range refused");
#ifdef ZHEX_MOJO
	CHECK(fx_kernel_check(FX_KERNEL_MOJO, &why) == 0 && fx_kernels[FX_KERNEL_MOJO].iterate,
	      "Mojo kernel built in");
#else
	why = NULL;
	CHECK(fx_kernel_check(FX_KERNEL_MOJO, &why) == -1 && why &&
	      strstr(why, "not in this build") && !fx_kernels[FX_KERNEL_MOJO].iterate,
	      "C-only build refuses the Mojo kernel: %s", why ? why : "-");
#endif
}

int main(void)
{
	test_expr();
	test_params();
	test_post();
	test_effects();
	test_kernels();
	printf("%d checks, %d failed\n", checks, fails);
	return fails != 0;
}
