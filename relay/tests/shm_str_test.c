// SPDX-License-Identifier: Apache-2.0
/* Host test of the relay's frame-ring string copy (shm_str_test.sh). */
#define main relay_main
#include "../zhex-relay.c"
#undef main

static int fails;

static void check(const char *what, const char *got, const char *want)
{
	if (strcmp(got, want)) {
		printf("FAIL %s: got \"%s\", want \"%s\"\n", what, got, want);
		fails++;
	}
}

int main(void)
{
	static const char *fps[] = {
		"", "U", "UQEI-261218-4", "UQADSP-261218-4", "UQADSP-261218-39",
		"UQADSP-261218-100", "0123456789abcdef0123456789abcde",
	};
	char src[64 + 32] __attribute__((aligned(64)));
	char dst[33], what[80];

	for (size_t k = 0; k < sizeof(fps) / sizeof(fps[0]); k++)
		for (size_t off = 0; off < 8; off++) {
			memset(src, 'x', sizeof(src));
			memcpy(src + off, fps[k], strlen(fps[k]) + 1);
			memset(dst, '?', sizeof(dst));
			shm_str(dst, src + off, sizeof(dst));
			snprintf(what, sizeof(what), "len %zu off %zu", strlen(fps[k]), off);
			check(what, dst, fps[k]);
		}

	/* a full 32-byte field without a terminator */
	memset(src, 'A', 32);
	src[32] = 'B';
	shm_str(dst, src, sizeof(dst));
	check("unterminated 32", dst, "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA");

	/* a short destination truncates */
	shm_str(dst, "UQADSP-261218-39", 7);
	check("truncated", dst, "UQADSP");

	printf("%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
	return fails != 0;
}
