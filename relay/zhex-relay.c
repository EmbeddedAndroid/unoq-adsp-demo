// SPDX-License-Identifier: Apache-2.0
/*
 * zhex-relay: Linux side of the UNO Q ADSP demo.
 *
 * Zephyr on the ADSP renders frames into a ring in the ADSP carveout and
 * writes its console into a byte ring next to it. This daemon maps both
 * through /dev/mem and
 *  - sends the newest frame to the STM32 over the SPI bridge (64-byte
 *    CRC-16 blocks, RDY flow control, protocol of the charlieplex_bridge
 *    sample) and checks the MCU's echo of the frame CRC;
 *  - exposes the DSP console as a pty linked at /dev/ttyHEX0 and appends
 *    it to /run/zhex/console.log; what is typed there goes to the DSP's
 *    shell through the input ring of the control block;
 *  - writes counters to /run/zhex/status and logs the first frame the MCU
 *    confirmed (CLOCK_BOOTTIME) to the kernel log.
 *
 * "zhex-relay set key=value..." instead writes a parameter request into
 * the control block (effect speed bright contrast seed expr text ei), waits
 * for the DSP to check it and prints the outcome.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/spi/spidev.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "zhex_shm.h"

#define BLOCK		64
#define CRC_OFF		(BLOCK - 2)
#define MAGIC		0xa5
#define VERSION		0x01
#define TYPE_FB		0x01
#define TYPE_FB_GRAY	0x06
#define TYPE_STATUS	0x10
#define RAMLOG_MAGIC	0x4c58485au

struct ramlog {
	uint32_t magic, len, dropped, heartbeat, uptime_ms, reserved[3];
	char fp[64];
	char text[];
};

#define FX_NAME(id, name) name,
static const char *const fx_names[] = { ZHEX_FX_LIST(FX_NAME) };
static const char *const ei_names[] = { ZHEX_EI_LIST(FX_NAME) };
#undef FX_NAME

static const char *const req_status[] = {
	"ok", "bad effect", "speed out of range", "bright out of range",
	"contrast out of range", "bad formula", "bad text", "unsupported version",
	"bad ei input",
};

static const char *tty_link = "/dev/ttyHEX0";
static volatile sig_atomic_t stop;

static uint64_t now_ms(clockid_t c)
{
	struct timespec ts;

	clock_gettime(c, &ts);
	return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void klog(const char *fmt, ...)
{
	char buf[256];
	va_list ap;
	int fd, n;

	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	fprintf(stderr, "%s\n", buf);
	fd = open("/dev/kmsg", O_WRONLY);
	if (fd >= 0) {
		dprintf(fd, "zhex-relay: %.*s\n", n, buf);
		close(fd);
	}
}

static uint16_t crc16(const uint8_t *p, size_t n)
{
	uint16_t crc = 0xffff;

	for (size_t i = 0; i < n; i++) {
		crc ^= (uint16_t)p[i] << 8;
		for (int b = 0; b < 8; b++)
			crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1;
	}
	return crc;
}

/* Find the spidev of the "arduino,unoq-mcu" node, binding spidev to it if needed. */
static int open_spidev(char *path, size_t len)
{
	DIR *d = opendir("/sys/bus/spi/devices");
	struct dirent *e;
	char p[256], buf[128];
	int fd = -1;

	if (!d)
		return -1;
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.')
			continue;
		snprintf(p, sizeof(p), "/sys/bus/spi/devices/%s/of_node/compatible", e->d_name);
		FILE *f = fopen(p, "r");

		if (!f)
			continue;
		size_t n = fread(buf, 1, sizeof(buf) - 1, f);

		fclose(f);
		buf[n] = 0;
		if (!strstr(buf, "arduino,unoq-mcu"))
			continue;
		snprintf(p, sizeof(p), "/sys/bus/spi/devices/%s/spidev", e->d_name);
		DIR *s = opendir(p);

		if (!s) {
			/* not bound: override to spidev */
			snprintf(p, sizeof(p), "/sys/bus/spi/devices/%s/driver_override", e->d_name);
			int o = open(p, O_WRONLY);

			if (o >= 0) {
				dprintf(o, "spidev");
				close(o);
			}
			o = open("/sys/bus/spi/drivers/spidev/bind", O_WRONLY);
			if (o >= 0) {
				dprintf(o, "%s", e->d_name);
				close(o);
			}
			snprintf(p, sizeof(p), "/sys/bus/spi/devices/%s/spidev", e->d_name);
			s = opendir(p);
		}
		if (!s)
			continue;
		struct dirent *se;

		while ((se = readdir(s))) {
			if (strncmp(se->d_name, "spidev", 6))
				continue;
			snprintf(path, len, "/dev/%s", se->d_name);
			for (int i = 0; i < 50 && fd < 0; i++) {
				fd = open(path, O_RDWR);
				if (fd < 0)
					usleep(20000);
			}
			break;
		}
		closedir(s);
		break;
	}
	closedir(d);
	if (fd >= 0) {
		uint8_t mode = SPI_MODE_0, bits = 8;
		uint32_t hz = 2000000;

		ioctl(fd, SPI_IOC_WR_MODE, &mode);
		ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits);
		ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &hz);
	}
	return fd;
}

/* RDY: STM32 PG13 -> TLMM GPIO 70. */
static int open_rdy(void)
{
	for (int n = 0; n < 8; n++) {
		char p[32];
		struct gpiochip_info ci;
		int cfd;

		snprintf(p, sizeof(p), "/dev/gpiochip%d", n);
		cfd = open(p, O_RDWR);
		if (cfd < 0)
			continue;
		if (ioctl(cfd, GPIO_GET_CHIPINFO_IOCTL, &ci) == 0 &&
		    strstr(ci.label, "pinctrl") && ci.lines > 70) {
			struct gpio_v2_line_request req;

			memset(&req, 0, sizeof(req));
			req.offsets[0] = 70;
			req.num_lines = 1;
			req.config.flags = GPIO_V2_LINE_FLAG_INPUT;
			strcpy(req.consumer, "zhex-rdy");
			if (ioctl(cfd, GPIO_V2_GET_LINE_IOCTL, &req) == 0) {
				close(cfd);
				return req.fd;
			}
		}
		close(cfd);
	}
	return -1;
}

static int rdy_high(int lfd)
{
	struct gpio_v2_line_values v = { .mask = 1 };

	if (lfd < 0)
		return 1;
	if (ioctl(lfd, GPIO_V2_LINE_GET_VALUES_IOCTL, &v))
		return 1;
	return v.bits & 1;
}

static int xfer(int fd, const uint8_t *tx, uint8_t *rx)
{
	struct spi_ioc_transfer t = {
		.tx_buf = (uintptr_t)tx, .rx_buf = (uintptr_t)rx,
		.len = BLOCK, .speed_hz = 2000000, .bits_per_word = 8,
	};

	return ioctl(fd, SPI_IOC_MESSAGE(1), &t);
}

struct mcu_status {
	int valid;
	uint32_t frames_drawn, blocks, crc_err;
	uint8_t last_seq, last_type, state;
	uint16_t fb_crc;
	int has_fb_crc;
};

static void parse_status(const uint8_t *rx, struct mcu_status *st)
{
	st->valid = 0;
	if (rx[0] != MAGIC || rx[2] != TYPE_STATUS)
		return;
	if (crc16(rx, CRC_OFF) != (uint16_t)(rx[CRC_OFF] | rx[CRC_OFF + 1] << 8))
		return;
	const uint8_t *b = rx + 5;

	memcpy(&st->frames_drawn, b, 4);
	memcpy(&st->blocks, b + 4, 4);
	memcpy(&st->crc_err, b + 8, 4);
	st->last_seq = b[12];
	st->last_type = b[13];
	st->state = b[14];
	st->has_fb_crc = rx[4] >= 24;
	if (st->has_fb_crc)
		memcpy(&st->fb_crc, b + 22, 2);
	st->valid = 1;
}

static int make_pty(void)
{
	int m = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
	struct termios t;

	if (m < 0 || grantpt(m) || unlockpt(m))
		return -1;
	const char *s = ptsname(m);

	/* keep the slave open so writes do not fail before a reader appears */
	int sl = open(s, O_RDWR | O_NOCTTY);

	if (sl >= 0 && tcgetattr(sl, &t) == 0) {
		t.c_oflag &= ~OPOST;
		t.c_lflag &= ~(ECHO | ICANON);
		tcsetattr(sl, TCSANOW, &t);
	}
	unlink(tty_link);
	if (symlink(s, tty_link))
		perror("symlink");
	return m;
}

/* Linux half of the control block; keep the counters of a previous run. */
static void ctrl_init(volatile struct zhex_ctrl *c)
{
	if (c->magic == ZHEX_CTRL_MAGIC && c->version == ZHEX_CTRL_VERSION)
		return;
	c->magic = 0;
	c->version = ZHEX_CTRL_VERSION;
	/* a DSP already serving the block took these as its starting point */
	c->req_seq = c->dsp.req_done;
	c->in_wr = c->dsp.in_rd;
	__sync_synchronize();
	c->magic = ZHEX_CTRL_MAGIC;
}

/* Move typed bytes into the input ring, as many as it has room for. */
static void ctrl_input(volatile struct zhex_ctrl *c, int pty)
{
	char buf[256];
	uint32_t wr = c->in_wr, rd = c->dsp.in_rd;
	uint32_t room = wr - rd > ZHEX_IN_SIZE ? ZHEX_IN_SIZE : ZHEX_IN_SIZE - (wr - rd);
	ssize_t n;

	if (pty < 0 || c->dsp.magic != ZHEX_CTRL_MAGIC || room == 0)
		return;
	n = read(pty, buf, room < sizeof(buf) ? room : sizeof(buf));
	if (n <= 0)
		return;
	for (ssize_t i = 0; i < n; i++)
		c->in[(wr + i) % ZHEX_IN_SIZE] = buf[i];
	__sync_synchronize();
	c->in_wr = wr + n;
}

/*
 * /dev/mem maps the shared page as Device memory, where the unaligned
 * accesses of the libc memcpy fault: copy the parameters a word at a time.
 */
_Static_assert(sizeof(struct zhex_params) % 4 == 0, "zhex_params is copied in words");

static void params_get(struct zhex_params *p, const volatile struct zhex_params *src)
{
	const volatile uint32_t *s = (const volatile uint32_t *)src;
	uint32_t *d = (uint32_t *)p;

	for (size_t i = 0; i < sizeof(*p) / 4; i++)
		d[i] = s[i];
}

static void params_put(volatile struct zhex_params *dst, const struct zhex_params *p)
{
	const uint32_t *s = (const uint32_t *)p;
	volatile uint32_t *d = (volatile uint32_t *)dst;

	for (size_t i = 0; i < sizeof(*p) / 4; i++)
		d[i] = s[i];
}

/*
 * Strings in the frame ring: libc string functions read them with
 * overlapping unaligned loads, which fault (SIGBUS, BUS_ADRALN) on this
 * mapping for most lengths. Read a byte at a time. Out of line and not
 * cloned so that relay/tests/shm_str_test.sh can check its loads.
 */
static __attribute__((noinline, noclone)) void shm_str(char *dst, const volatile char *src, size_t n)
{
	size_t i;

	for (i = 0; i + 1 < n; i++) {
		char c = src[i];

		if (!c)
			break;
		dst[i] = c;
	}
	dst[i] = 0;
}

static int set_params(volatile struct zhex_ctrl *c, int argc, char **argv)
{
	struct zhex_params p;
	uint32_t seq;

	if (c->dsp.magic != ZHEX_CTRL_MAGIC) {
		fprintf(stderr, "zhex-relay: the DSP does not serve the control block\n");
		return 1;
	}
	ctrl_init(c);
	params_get(&p, &c->dsp.cur);
	for (int a = 0; a < argc; a++) {
		char *v = strchr(argv[a], '=');
		uint32_t *num = NULL;

		if (!v) {
			fprintf(stderr, "zhex-relay: expected key=value, got %s\n", argv[a]);
			return 1;
		}
		*v++ = 0;
		if (!strcmp(argv[a], "effect")) {
			p.effect = ~0u;
			for (unsigned int k = 0; k < ZHEX_FX_COUNT; k++)
				if (!strcmp(v, fx_names[k]))
					p.effect = k;
			if (p.effect == ~0u) {
				fprintf(stderr, "zhex-relay: unknown effect %s\n", v);
				return 1;
			}
		} else if (!strcmp(argv[a], "ei")) {
			p.ei_input = ~0u;
			for (unsigned int k = 0; k < ZHEX_EI_COUNT; k++)
				if (!strcmp(v, ei_names[k]))
					p.ei_input = k;
			if (p.ei_input == ~0u) {
				fprintf(stderr, "zhex-relay: unknown ei input %s\n", v);
				return 1;
			}
		} else if (!strcmp(argv[a], "expr") || !strcmp(argv[a], "text")) {
			char *dst = argv[a][0] == 'e' ? p.expr : p.text;
			size_t len = argv[a][0] == 'e' ? sizeof(p.expr) : sizeof(p.text);

			/* the DSP checks termination; pass it what it would reject */
			memset(dst, 0, len);
			memcpy(dst, v, strlen(v) < len ? strlen(v) : len);
		} else if (!strcmp(argv[a], "speed")) {
			num = &p.speed;
		} else if (!strcmp(argv[a], "bright")) {
			num = &p.bright;
		} else if (!strcmp(argv[a], "contrast")) {
			num = &p.contrast;
		} else if (!strcmp(argv[a], "seed")) {
			num = &p.seed;
		} else {
			fprintf(stderr, "zhex-relay: unknown key %s\n", argv[a]);
			return 1;
		}
		if (num) {
			char *end;
			unsigned long n = strtoul(v, &end, 0);

			if (!*v || *end) {
				fprintf(stderr, "zhex-relay: %s: not a number: %s\n", argv[a], v);
				return 1;
			}
			*num = (uint32_t)n;
		}
	}
	params_put(&c->req, &p);
	__sync_synchronize();
	seq = c->req_seq + 1;
	if (seq == 0)
		seq = 1;
	c->req_seq = seq;
	for (int i = 0; i < 200 && c->dsp.req_done != seq; i++)
		usleep(10000);
	if (c->dsp.req_done != seq) {
		fprintf(stderr, "zhex-relay: request %u not handled by the DSP within 2 s\n", seq);
		return 1;
	}
	uint32_t st = c->dsp.req_status;

	printf("request %u: %s\n", seq, st < sizeof(req_status) / sizeof(req_status[0]) ?
	       req_status[st] : "unknown status");
	return st == ZHEX_REQ_OK ? 0 : 2;
}

static void on_sig(int s)
{
	(void)s;
	stop = 1;
}

int main(int argc, char **argv)
{
	int set = argc > 1 && !strcmp(argv[1], "set");
	int once_s = argc > 1 && !set ? atoi(argv[1]) : 0;	/* run N seconds then exit (tests) */
	uint64_t t0 = now_ms(CLOCK_MONOTONIC);
	int mfd = open("/dev/mem", O_RDWR | O_SYNC);

	if (mfd < 0) {
		perror("/dev/mem");
		return 1;
	}
	uint8_t *shm = mmap(NULL, ZHEX_SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, mfd,
			    ZHEX_SHM_BASE);

	if (shm == MAP_FAILED) {
		perror("mmap");
		return 1;
	}
	volatile struct ramlog *rl = (volatile struct ramlog *)shm;
	volatile struct zhex_frames *fr = (volatile struct zhex_frames *)(shm + ZHEX_FRAMES_OFF);
	volatile struct zhex_ctrl *ctl = (volatile struct zhex_ctrl *)(shm + ZHEX_CTRL_OFF);

	if (set)
		return set_params(ctl, argc - 2, argv + 2);
	ctrl_init(ctl);

	signal(SIGTERM, on_sig);
	signal(SIGINT, on_sig);
	signal(SIGPIPE, SIG_IGN);
	mkdir("/run/zhex", 0755);
	int pty = make_pty();
	FILE *clog = fopen("/run/zhex/console.log", "a");
	char spipath[64] = "";
	int spi = -1, rdy = open_rdy();
	uint32_t rd = 0, last_head = 0, sent = 0, acked = 0, mismatch = 0, skipped = 0;
	uint32_t prev_drawn = 0, base_drawn = 0;
	int have_base = 0, first_logged = 0, spi_warned = 0;
	uint8_t seq = 0, tx[BLOCK], rx[BLOCK];
	uint16_t sent_crc[256] = { 0 };
	struct mcu_status st = { 0 };
	uint64_t last_stat = 0;
	uint8_t last_pix[ZHEX_NPIX] = { 0 };
	unsigned int last_effect = 0, last_hint = 0;

	klog("start, rdy %s, console %s", rdy >= 0 ? "gpio70" : "none", pty >= 0 ? tty_link : "none");
	while (!stop) {
		/* console ring */
		if (rl->magic == RAMLOG_MAGIC && rl->reserved[1] == 1) {
			uint32_t cap = rl->reserved[0], len = rl->len;

			if (len < rd)
				rd = 0;	/* DSP restarted */
			if (len - rd > cap)
				rd = len - cap;
			while (rd != len) {
				char c = rl->text[rd % cap];

				if (pty >= 0)
					(void)!write(pty, &c, 1);
				if (clog)
					fputc(c, clog);
				rd++;
			}
			if (clog)
				fflush(clog);
		}

		ctrl_input(ctl, pty);

		/* frames */
		uint32_t head = fr->magic == ZHEX_FRAMES_MAGIC ? fr->head : 0;

		if (head && head != last_head) {
			volatile struct zhex_frame *f = &fr->f[head % ZHEX_SLOTS];
			uint8_t pix[ZHEX_NPIX];

			for (unsigned int i = 0; i < ZHEX_NPIX; i++)
				pix[i] = f->pix[i];
			unsigned int effect = f->effect, hint = f->zoom_q16;

			if (f->seq == head) {
				memcpy(last_pix, pix, sizeof(pix));
				last_effect = effect;
				last_hint = hint;
				if (last_head && head > last_head + 1)
					skipped += head - last_head - 1;
				last_head = head;
				if (spi < 0) {
					spi = open_spidev(spipath, sizeof(spipath));
					if (spi < 0 && !spi_warned) {
						klog("no spidev for arduino,unoq-mcu yet");
						spi_warned = 1;
					}
					if (spi >= 0)
						klog("spi %s", spipath);
				}
				if (spi >= 0) {
					memset(tx, 0, sizeof(tx));
					tx[0] = MAGIC;
					tx[1] = VERSION;
					tx[2] = TYPE_FB_GRAY;
					tx[3] = ++seq;
					tx[4] = ZHEX_NPIX / 2;
					for (unsigned int i = 0; i < ZHEX_NPIX; i += 2)
						tx[5 + i / 2] = (pix[i] & 15) | (pix[i + 1] & 15) << 4;
					sent_crc[seq] = crc16(tx + 5, ZHEX_NPIX / 2);
					uint16_t c = crc16(tx, CRC_OFF);

					tx[CRC_OFF] = c & 0xff;
					tx[CRC_OFF + 1] = c >> 8;
					for (int i = 0; i < 200 && !rdy_high(rdy); i++)
						usleep(100);
					if (xfer(spi, tx, rx) == BLOCK) {
						sent++;
						parse_status(rx, &st);
						if (st.valid) {
							if (!have_base) {
								/* the MCU may still echo a frame of a previous relay */
								base_drawn = prev_drawn = st.frames_drawn;
								have_base = 1;
							}
							if (st.frames_drawn != prev_drawn && st.has_fb_crc) {
								if (st.fb_crc == sent_crc[st.last_seq])
									acked++;
								else
									mismatch++;
							}
							prev_drawn = st.frames_drawn;
							if (!first_logged && acked) {
								klog("first DSP frame on the LED matrix: dsp frame %u, mcu frames %u, boottime %llu ms, relay +%llu ms",
								     head, st.frames_drawn,
								     (unsigned long long)now_ms(CLOCK_BOOTTIME),
								     (unsigned long long)(now_ms(CLOCK_MONOTONIC) - t0));
								first_logged = 1;
							}
						}
					}
				}
			}
		}

		uint64_t n = now_ms(CLOCK_MONOTONIC);

		if (n - last_stat >= 1000) {
			FILE *s = fopen("/run/zhex/status.tmp", "w");

			if (s) {
				char hex[ZHEX_NPIX + 1], fp[sizeof(fr->fp) + 1] = "";
				unsigned int lit = 0;

				if (fr->magic == ZHEX_FRAMES_MAGIC)
					shm_str(fp, fr->fp, sizeof(fp));

				for (unsigned int i = 0; i < ZHEX_NPIX; i++) {
					hex[i] = "0123456789abcdef"[last_pix[i] & 15];
					lit += last_pix[i] != 0;
				}
				hex[ZHEX_NPIX] = 0;
				fprintf(s, "dsp_fp=%s\ndsp_head=%u\nsent=%u\nmcu_valid=%d\nmcu_frames_drawn=%u\n"
					"mcu_frames_since_start=%u\nmcu_crc_err=%u\nfb_crc_match=%u\nfb_crc_mismatch=%u\n"
					"dsp_frames_skipped=%u\nlast_compute_us=%u\nspidev=%s\n",
					fp,
					last_head, sent, st.valid, st.frames_drawn,
					st.frames_drawn - base_drawn, st.crc_err, acked, mismatch, skipped,
					last_head ? fr->f[last_head % ZHEX_SLOTS].compute_us : 0, spipath);
				fprintf(s, "ctrl=%s\nfx_effect=%s\nfx_speed=%u\nfx_bright=%u\nfx_contrast=%u\n"
					"fx_ei=%s\nreq_seq=%u\nreq_done=%u\nreq_status=%u\ninput_wr=%u\ninput_rd=%u\n"
					"frame_effect=%s\nframe_hint=%u\nframe_lit=%u\nframe=%s\n",
					ctl->dsp.magic == ZHEX_CTRL_MAGIC ? "dsp" : "none",
					ctl->dsp.cur.effect < ZHEX_FX_COUNT ? fx_names[ctl->dsp.cur.effect] : "?",
					ctl->dsp.cur.speed, ctl->dsp.cur.bright, ctl->dsp.cur.contrast,
					ctl->dsp.cur.ei_input < ZHEX_EI_COUNT ? ei_names[ctl->dsp.cur.ei_input] : "?",
					ctl->req_seq, ctl->dsp.req_done, ctl->dsp.req_status,
					ctl->in_wr, ctl->dsp.in_rd,
					last_effect < ZHEX_FX_COUNT ? fx_names[last_effect] : "?",
					last_hint, lit, hex);
				fclose(s);
				rename("/run/zhex/status.tmp", "/run/zhex/status");
			}
			last_stat = n;
			if (once_s && n - t0 >= (uint64_t)once_s * 1000)
				break;
		}
		usleep(2000);
	}
	unlink(tty_link);
	klog("stop: sent %u, crc match %u, mismatch %u", sent, acked, mismatch);
	return 0;
}
