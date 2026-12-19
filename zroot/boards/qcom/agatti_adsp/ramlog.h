/* SPDX-License-Identifier: Apache-2.0 */
#ifndef ZHEX_RAMLOG_H_
#define ZHEX_RAMLOG_H_

#include <stddef.h>
#include <stdint.h>

/* "ZHXL" little endian */
#define ZHEX_RAMLOG_MAGIC 0x4c58485aU

struct zhex_ramlog {
	uint32_t magic;
	uint32_t len;
	uint32_t dropped;
	uint32_t heartbeat;
	uint32_t uptime_ms;
	uint32_t reserved[3];
	char fp[64];
	char text[];
};

void zhex_ramlog_sync(void);

/* Append len bytes and make them visible to the host at once. */
void zhex_ramlog_write(const void *data, size_t len);

/* Write [p, p + len) back to DDR so the host sees it: whatever the guest
 * mapping says, writes to shared memory sit in L2 until cleaned.
 */
void zhex_cache_clean(const void *p, size_t len);

#endif
