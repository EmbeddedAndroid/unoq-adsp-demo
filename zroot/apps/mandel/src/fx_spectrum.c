/*
 * Spectrum analyser: a synthesized signal (a chord progression plus a
 * rising chirp) is sampled at 8 kHz, windowed and run through a 128 point
 * fixed-point FFT every frame; 13 log-spaced bands from 125 Hz to 3.9 kHz
 * become bars with falling peak dots. No FPU: everything is Q15/Q16.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include "fx.h"

#define W ZHEX_W
#define H ZHEX_H

#define FS		8000U
#define N		128U
#define LOG2N		7U
#define SINE_BITS	10U
#define SINE_N		(1U << SINE_BITS)

/* FFT bin edges of the 13 bands, 62.5 Hz per bin */
static const uint8_t band_edge[W + 1] = { 2, 3, 4, 5, 6, 8, 10, 13, 17, 22, 28, 37, 48, 63 };

/* chord tones in Hz: Am, F, C, G, two seconds each */
static const uint16_t chords[4][3] = {
	{ 220, 262, 330 }, { 175, 220, 262 }, { 262, 330, 392 }, { 196, 247, 294 },
};
#define CHORD_MS	2000U
#define CHIRP_MS	6000U
#define CHIRP_LO	150U
#define CHIRP_HI	3600U

static int16_t sine[SINE_N];		/* Q15, one turn */
static int16_t hann[N];			/* Q15 */
static int32_t re[N], im[N];
static int32_t bar_q8[W], peak_q8[W];
static uint32_t peak_hold[W];
static int tables_ready;

static void tables(void)
{
	/* fx_sin takes Q16 radians; 2 pi in Q16 is 411775 */
	for (uint32_t k = 0; k < SINE_N; k++) {
		int32_t v = fx_sin((int32_t)((411775ULL * k) / SINE_N));

		sine[k] = (int16_t)(v >= FX_ONE ? 32767 : v >> 1);
	}
	for (uint32_t n = 0; n < N; n++) {
		/* 0.5 - 0.5 cos(2 pi n / N) */
		int32_t c = sine[(n * SINE_N / N + SINE_N / 4) % SINE_N];

		hann[n] = (int16_t)((32767 - c) / 2);
	}
	tables_ready = 1;
}

static inline int32_t sin_turn(uint32_t phase)
{
	return sine[phase >> (32U - SINE_BITS)];
}

/* phase increment per sample for f Hz, a turn is 2^32 */
static inline uint32_t inc(uint32_t f_hz)
{
	return (uint32_t)(((uint64_t)f_hz << 32) / FS);
}

/* Exponential chirp frequency at ms into its sweep: lo * (hi/lo)^(ms/T) */
static uint32_t chirp_hz(uint32_t ms)
{
	/* (hi/lo) = 24 = 2^4.585; 2^frac by a short polynomial in Q16 */
	uint32_t e_q16 = (uint32_t)(((uint64_t)ms * 300482U) / CHIRP_MS);	/* 4.585 * 65536 */
	uint32_t ip = e_q16 >> 16, fr = e_q16 & 0xffffU;
	/* 2^f ~ 1 + 0.6565 f + 0.3435 f^2 on [0, 1) */
	uint64_t p = 65536U + ((43025ULL * fr) >> 16) + ((((22511ULL * fr) >> 16) * fr) >> 16);

	return (uint32_t)(((uint64_t)CHIRP_LO << ip) * p >> 16);
}

static void synth(uint32_t t_ms, uint32_t *rng)
{
	const uint16_t *ch = chords[(t_ms / CHORD_MS) % 4];
	uint32_t s0 = t_ms * (FS / 1000U);	/* first sample index */
	uint32_t cf = chirp_hz(t_ms % CHIRP_MS);
	uint32_t ph[4], dp[4];

	for (int k = 0; k < 3; k++) {
		dp[k] = inc(ch[k]);
		ph[k] = dp[k] * s0;
	}
	dp[3] = inc(cf);
	ph[3] = dp[3] * s0;
	for (uint32_t n = 0; n < N; n++) {
		/* chord 3 x 0.2, chirp 0.3, a little noise */
		int32_t s = (sin_turn(ph[0]) + sin_turn(ph[1]) + sin_turn(ph[2])) / 5 +
			    sin_turn(ph[3]) * 3 / 10;

		*rng ^= *rng << 13;
		*rng ^= *rng >> 17;
		*rng ^= *rng << 5;
		s += (int32_t)(*rng & 0x3ffU) - 512;
		for (int k = 0; k < 4; k++) {
			ph[k] += dp[k];
		}
		re[n] = (s * hann[n]) >> 15;
		im[n] = 0;
	}
}

/* In-place radix-2 DIT FFT, each stage scaled by 1/2. */
static void fft(void)
{
	for (uint32_t i = 1, j = 0; i < N; i++) {
		uint32_t bit = N >> 1;

		for (; j & bit; bit >>= 1) {
			j ^= bit;
		}
		j ^= bit;
		if (i < j) {
			int32_t t = re[i];

			re[i] = re[j];
			re[j] = t;
		}
	}
	for (uint32_t len = 2; len <= N; len <<= 1) {
		uint32_t step = SINE_N / len;

		for (uint32_t i = 0; i < N; i += len) {
			for (uint32_t k = 0; k < len / 2; k++) {
				/* w = exp(-2 pi i k / len) */
				int32_t wr = sine[(k * step + SINE_N / 4) % SINE_N];
				int32_t wi = -sine[k * step];
				uint32_t a = i + k, b = a + len / 2;
				int32_t tr = (int32_t)(((int64_t)re[b] * wr - (int64_t)im[b] * wi) >> 15);
				int32_t ti = (int32_t)(((int64_t)re[b] * wi + (int64_t)im[b] * wr) >> 15);

				re[b] = (re[a] - tr) >> 1;
				im[b] = (im[a] - ti) >> 1;
				re[a] = (re[a] + tr) >> 1;
				im[a] = (im[a] + ti) >> 1;
			}
		}
	}
}

/* log2 in Q8 */
static int32_t log2_q8(uint64_t v)
{
	int32_t l = 0;

	if (v == 0) {
		return 0;
	}
	while (v >= 512U) {
		v >>= 1;
		l++;
	}
	while (v < 256U) {
		v <<= 1;
		l--;
	}
	/* v in [256, 512): log2(v/256) ~ (v - 256) / 256 with a small correction */
	int32_t f = (int32_t)v - 256;

	return (l + 8) * 256 + f + (f * (256 - f)) / 768;
}

/* bar scale: 3 dB per row above the floor (log2 of power, Q8) */
#define FLOOR_Q8	(16 * 256)
#define ROW_Q8		256
#define FALL_Q8_S	(14 * 256)	/* rows per second */
#define PEAK_HOLD_MS	400U

void fx_spectrum_start(struct fx_ctx *c)
{
	(void)c;
	if (!tables_ready) {
		tables();
	}
	memset(bar_q8, 0, sizeof(bar_q8));
	memset(peak_q8, 0, sizeof(peak_q8));
	memset(peak_hold, 0, sizeof(peak_hold));
}

void fx_spectrum_render(struct fx_ctx *c, uint8_t *pix)
{
	uint64_t best = 0;
	uint32_t best_bin = 0;

	if (!tables_ready) {
		tables();
	}
	synth(c->t_ms, &c->rng);
	fft();
	memset(pix, 0, ZHEX_NPIX);
	for (unsigned int x = 0; x < W; x++) {
		uint64_t m = 0;

		for (unsigned int k = band_edge[x]; k < band_edge[x + 1]; k++) {
			uint64_t p = (uint64_t)((int64_t)re[k] * re[k]) + (uint64_t)((int64_t)im[k] * im[k]);

			m = p > m ? p : m;
			if (p > best) {
				best = p;
				best_bin = k;
			}
		}
		/* bar height in rows, Q8 */
		int32_t h = (log2_q8(m) - FLOOR_Q8) * 256 / ROW_Q8;

		h = h < 0 ? 0 : (h > (int32_t)(H << 8) ? (int32_t)(H << 8) : h);
		/* bars jump up and fall at FALL_Q8_S */
		int32_t fall = (int32_t)(FALL_Q8_S * c->dt_ms / 1000U);

		bar_q8[x] = h > bar_q8[x] - fall ? h : bar_q8[x] - fall;
		if (bar_q8[x] >= peak_q8[x]) {
			peak_q8[x] = bar_q8[x];
			peak_hold[x] = PEAK_HOLD_MS;
		} else if (peak_hold[x] > c->dt_ms) {
			peak_hold[x] -= c->dt_ms;
		} else {
			peak_hold[x] = 0;
			peak_q8[x] -= fall / 2;
			peak_q8[x] = peak_q8[x] < bar_q8[x] ? bar_q8[x] : peak_q8[x];
		}

		uint32_t rows = (uint32_t)(bar_q8[x] + 128) >> 8;
		uint32_t peak = (uint32_t)(peak_q8[x] + 128) >> 8;

		for (uint32_t r = 0; r < rows; r++) {
			pix[(H - 1 - r) * W + x] = 15;
		}
		if (peak > rows && peak <= H) {
			pix[(H - peak) * W + x] = 6;
		}
	}
	/* frame record: the strongest frequency in Hz */
	c->compute_hint = best_bin * FS / N;
}
