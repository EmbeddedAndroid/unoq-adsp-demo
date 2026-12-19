/* memdump ADDR LEN: copy physical memory to stdout through an uncached
 * /dev/mem mapping (read() faults on no-map carveouts on arm64).
 * memdump -z ADDR LEN: zero it instead (the DSP must be offline).
 * memdump -w ADDR VAL: write one 32-bit word (diagnostics).
 * memdump -s ADDR N USEC: sample one word N times, print each change. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	int zero = argc == 4 && !strcmp(argv[1], "-z");

	if (argc == 5 && !strcmp(argv[1], "-s")) {
		unsigned long a = strtoul(argv[2], NULL, 0), b = a & ~4095UL;
		long n = strtol(argv[3], NULL, 0), us = strtol(argv[4], NULL, 0);
		int f = open("/dev/mem", O_RDONLY | O_SYNC);
		volatile unsigned int *q;
		unsigned int last = 0xdeadbeef;
		struct timespec t;

		if (f < 0)
			return 1;
		q = mmap(NULL, 4096, PROT_READ, MAP_SHARED, f, b);
		if (q == MAP_FAILED)
			return 1;
		for (long i = 0; i < n; i++) {
			unsigned int v = q[(a - b) / 4];

			if (v != last) {
				clock_gettime(CLOCK_MONOTONIC, &t);
				printf("%ld.%06ld %08x\n", (long)t.tv_sec, t.tv_nsec / 1000, v);
				fflush(stdout);
				last = v;
			}
			usleep(us);
		}
		return 0;
	}
	if (argc == 4 && !strcmp(argv[1], "-w")) {
		unsigned long a = strtoul(argv[2], NULL, 0), b = a & ~4095UL;
		int f = open("/dev/mem", O_RDWR | O_SYNC);
		volatile unsigned int *q;

		if (f < 0)
			return 1;
		q = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, f, b);
		if (q == MAP_FAILED)
			return 1;
		q[(a - b) / 4] = strtoul(argv[3], NULL, 0);
		return 0;
	}
	unsigned long a, l, pg = 4096, base, off;
	volatile unsigned int *p;
	int fd;

	if (argc != 3 + zero)
		return 2;
	a = strtoul(argv[1 + zero], NULL, 0);
	l = strtoul(argv[2 + zero], NULL, 0);
	base = a & ~(pg - 1);
	off = a - base;
	fd = open("/dev/mem", (zero ? O_RDWR : O_RDONLY) | O_SYNC);
	if (fd < 0) {
		perror("open /dev/mem");
		return 1;
	}
	p = mmap(NULL, l + off, zero ? PROT_READ | PROT_WRITE : PROT_READ, MAP_SHARED, fd, base);
	if (p == MAP_FAILED) {
		perror("mmap");
		return 1;
	}
	for (unsigned long i = 0; i < l; i += 4) {
		if (zero) {
			p[(off + i) / 4] = 0;
		} else {
			unsigned int w = p[(off + i) / 4];

			fwrite(&w, 4, 1, stdout);
		}
	}
	return 0;
}
