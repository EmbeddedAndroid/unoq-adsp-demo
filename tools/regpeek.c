/*
 * regpeek ADDR [N]: print N (default 1) 32-bit registers from ADDR through
 * an uncached /dev/mem mapping, one "addr value" line each.
 * regpeek -w ADDR VAL: write one 32-bit register, then print it. No libc, so the
 * static binary stays small enough to push over the board console.
 * Build: aarch64-linux-gnu-gcc -static -nostdlib -ffreestanding \
 *        -fno-stack-protector -fno-pie -Os -s
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#define SYS_openat	56
#define SYS_close	57
#define SYS_write	64
#define SYS_exit	93
#define SYS_mmap	222
#define AT_FDCWD	-100
#define O_RDONLY_SYNC	(0 | 04010000)
#define O_RDWR_SYNC	(2 | 04010000)
#define PROT_READ	1
#define PROT_WRITE	2
#define MAP_SHARED	1

static long sys6(long n, long a, long b, long c, long d, long e, long f)
{
	register long x8 __asm__("x8") = n;
	register long x0 __asm__("x0") = a;
	register long x1 __asm__("x1") = b;
	register long x2 __asm__("x2") = c;
	register long x3 __asm__("x3") = d;
	register long x4 __asm__("x4") = e;
	register long x5 __asm__("x5") = f;

	__asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
			 : "memory");
	return x0;
}

static void die(const char *m, int len);

/* the whole string as a decimal or 0x hex number, else exit */
static unsigned long parse(const char *s)
{
	unsigned long v = 0;
	int base = 10;

	if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
		base = 16;
		s += 2;
	}
	if (!*s)
		die("regpeek: bad number\n", 20);
	for (; *s; s++) {
		int d = *s >= '0' && *s <= '9' ? *s - '0' :
			*s >= 'a' && *s <= 'f' ? *s - 'a' + 10 :
			*s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : 99;

		if (d >= base || v > (~0UL - d) / base)
			die("regpeek: bad number\n", 20);
		v = v * base + d;
	}
	return v;
}

static char *hex(char *p, unsigned long v, int digits)
{
	for (int i = digits - 1; i >= 0; i--)
		*p++ = "0123456789abcdef"[(v >> (i * 4)) & 0xf];
	return p;
}

static void die(const char *m, int len)
{
	sys6(SYS_write, 2, (long)m, len, 0, 0, 0);
	sys6(SYS_exit, 1, 0, 0, 0, 0, 0);
}

static int run(int argc, char **argv)
{
	unsigned long a, n, base, off, len;
	volatile unsigned int *p;
	long fd;

	int w = argc > 1 && argv[1][0] == '-';

	if (argc < 2 || argc > 4 || (w && (argc != 4 || argv[1][1] != 'w' || argv[1][2])) ||
	    (!w && argc > 3))
		die("usage: regpeek ADDR [N] | -w ADDR VAL\n", 38);
	if (w) {
		argv++;
		argc = 2;
	}
	a = parse(argv[1]) & ~3UL;
	if (a == 0)
		die("regpeek: bad address\n", 21);
	n = argc > 2 ? parse(argv[2]) : 1;
	if (n == 0 || n > 4096)
		die("regpeek: bad N\n", 15);
	base = a & ~4095UL;
	off = a - base;
	len = (off + n * 4 + 4095) & ~4095UL;
	fd = sys6(SYS_openat, AT_FDCWD, (long)"/dev/mem", w ? O_RDWR_SYNC : O_RDONLY_SYNC, 0, 0, 0);
	if (fd < 0)
		die("regpeek: open /dev/mem\n", 23);
	p = (volatile unsigned int *)sys6(SYS_mmap, 0, len, w ? PROT_READ | PROT_WRITE : PROT_READ,
					  MAP_SHARED, fd, base);
	if ((unsigned long)p > -4096UL)
		die("regpeek: mmap\n", 14);
	if (w)
		p[off / 4] = (unsigned int)parse(argv[2]);
	for (unsigned long i = 0; i < n; i++) {
		char line[20], *q = line;

		q = hex(q, a + i * 4, 8);
		*q++ = ' ';
		q = hex(q, p[off / 4 + i], 8);
		*q++ = '\n';
		sys6(SYS_write, 1, (long)line, q - line, 0, 0, 0);
	}
	sys6(SYS_close, fd, 0, 0, 0, 0, 0);
	return 0;
}

__attribute__((used)) static void start_c(long *sp)
{
	sys6(SYS_exit, run((int)sp[0], (char **)(sp + 1)), 0, 0, 0, 0, 0);
}

__asm__(".global _start\n_start:\n\tmov x0, sp\n\tb start_c\n");
