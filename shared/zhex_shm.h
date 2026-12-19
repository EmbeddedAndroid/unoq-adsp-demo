/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Memory shared between Zephyr on the Agatti ADSP and the Linux relay.
 * Lives in the uncached 4 MiB page at the top of the ADSP carveout
 * (pil_adsp_mem 0x51a00000 + 28 MiB): the console ring at 0x53400000
 * (struct zhex_ramlog in the board's ramlog.h), the frame ring and the
 * control block here.
 */
#ifndef ZHEX_SHM_H_
#define ZHEX_SHM_H_

#include <stdint.h>

#define ZHEX_SHM_BASE		0x53400000u
#define ZHEX_SHM_SIZE		0x00200000u
#define ZHEX_FRAMES_OFF		0x00100000u

#define ZHEX_FRAMES_MAGIC	0x4d52465au	/* "ZFRM" */
#define ZHEX_W			13u
#define ZHEX_H			8u
#define ZHEX_NPIX		(ZHEX_W * ZHEX_H)
#define ZHEX_SLOTS		16u

struct zhex_frame {
	uint32_t seq;		/* frame number, 0 = slot never written */
	uint32_t compute_us;	/* DSP time spent rendering this frame */
	uint32_t uptime_ms;	/* DSP uptime when the frame was published */
	uint32_t zoom_q16;	/* effect defined: Mandelbrot scale per LED (Q4.28),
				 * spectrum peak (Hz), ei inference on the panel */
	uint8_t pix[ZHEX_NPIX];	/* brightness 0..15, row-major */
	uint8_t effect;		/* enum zhex_fx */
	uint8_t pad[7];
};

struct zhex_frames {
	uint32_t magic;
	uint32_t version;
	uint32_t width;
	uint32_t height;
	uint32_t slots;
	uint32_t head;		/* seq of the newest complete frame */
	uint32_t hexagon_rev;	/* REV as read by the DSP */
	uint32_t fps_target;
	char fp[32];		/* Zephyr build fingerprint */
	struct zhex_frame f[ZHEX_SLOTS];
};

/*
 * Control block, Linux -> DSP. Two halves, each written by one side only
 * and kept on separate cache lines, since the DSP must clean what it
 * writes and invalidate what it reads.
 *
 * Linux half: the console input ring (bytes typed on /dev/ttyHEX0, for
 * the Zephyr shell) and a parameter request. A writer fills req, then
 * bumps req_seq; the DSP checks every field, applies the whole request or
 * none of it, and reports req_seq and the outcome in its half. The DSP
 * reads the block once per frame.
 */
#define ZHEX_CTRL_OFF		0x00108000u	/* after the frame ring, below the breadcrumbs */
#define ZHEX_CTRL_MAGIC		0x4c54435au	/* "ZCTL" */
#define ZHEX_CTRL_VERSION	2u
#define ZHEX_IN_SIZE		1024u
#define ZHEX_EXPR_LEN		128u
#define ZHEX_TEXT_LEN		64u

#define ZHEX_FX_LIST(X)	\
	X(MANDEL, "mandel")	\
	X(RAMP, "ramp")		\
	X(RAIN, "rain")		\
	X(RIPPLE, "ripple")	\
	X(LIFE, "life")		\
	X(TEXT, "text")		\
	X(EXPR, "expr")		\
	X(FIRE, "fire")		\
	X(SPECTRUM, "spectrum")	\
	X(EI, "ei")		\
	X(AUTO, "auto")

#define ZHEX_FX_ENUM(id, name) ZHEX_FX_##id,
enum zhex_fx { ZHEX_FX_LIST(ZHEX_FX_ENUM) ZHEX_FX_COUNT };
#undef ZHEX_FX_ENUM

/* ei effect input: a motion in the model's label order, or a way to pick one */
#define ZHEX_EI_LIST(X)		\
	X(IDLE, "idle")		\
	X(SNAKE, "snake")	\
	X(UPDOWN, "updown")	\
	X(WAVE, "wave")		\
	X(RANDOM, "random")	\
	X(AUTO, "auto")

#define ZHEX_EI_ENUM(id, name) ZHEX_EI_##id,
enum zhex_ei_input { ZHEX_EI_LIST(ZHEX_EI_ENUM) ZHEX_EI_COUNT };
#undef ZHEX_EI_ENUM

#define ZHEX_SPEED_MIN		10u	/* percent */
#define ZHEX_SPEED_MAX		400u
#define ZHEX_LEVEL_MAX		15u

/* req_status */
#define ZHEX_REQ_OK		0u
#define ZHEX_REQ_EFFECT		1u
#define ZHEX_REQ_SPEED		2u
#define ZHEX_REQ_BRIGHT		3u
#define ZHEX_REQ_CONTRAST	4u
#define ZHEX_REQ_EXPR		5u
#define ZHEX_REQ_TEXT		6u
#define ZHEX_REQ_VERSION	7u
#define ZHEX_REQ_EI		8u

struct zhex_params {
	uint32_t effect;	/* enum zhex_fx */
	uint32_t speed;		/* percent of normal, ZHEX_SPEED_MIN..MAX */
	uint32_t bright;	/* peak level, 1..15 */
	uint32_t contrast;	/* levels below this are off, 0..15 */
	uint32_t seed;		/* rain, ripple, life */
	char expr[ZHEX_EXPR_LEN];	/* expr: f(t, i, x, y), NUL terminated */
	char text[ZHEX_TEXT_LEN];	/* text: NUL terminated */
	uint32_t ei_input;	/* enum zhex_ei_input */
};

struct zhex_ctrl {
	/* written by Linux */
	uint32_t magic;
	uint32_t version;
	uint32_t req_seq;	/* bumped after req is complete, 0 = none */
	uint32_t in_wr;		/* bytes ever written to in[] */
	struct zhex_params req;
	char in[ZHEX_IN_SIZE] __attribute__((aligned(64)));

	/* written by the DSP */
	struct {
		uint32_t magic;		/* ZHEX_CTRL_MAGIC once the DSP serves the block */
		uint32_t in_rd;		/* bytes of in[] consumed */
		uint32_t req_done;	/* req_seq of the last request handled */
		uint32_t req_status;	/* ZHEX_REQ_* for req_done */
		uint32_t frame_ms;	/* effect time */
		struct zhex_params cur;	/* parameters in force */
	} dsp __attribute__((aligned(64)));
};

#endif
