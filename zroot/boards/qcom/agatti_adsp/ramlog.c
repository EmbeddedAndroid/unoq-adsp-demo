/*
 * RAM log console for a DSP with no UART. printk and stdout land in a
 * ring buffer at a fixed carveout address that Linux reads through
 * /dev/mem: len counts every byte ever written, text[len % cap] is the
 * next one, so a reader that keeps its own index can tail it live.
 * Every line is cleaned to DDR (L1 by line, then the H2 L2 clean), since
 * the DSP may be reset at any moment without a flush.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/sys/printk-hooks.h>
#include <zephyr/sys/libc-hooks.h>
#include <hexagon_vm.h>
#include "ramlog.h"

#define LINE 32U
#define CAP (CONFIG_ZHEX_RAMLOG_SIZE - offsetof(struct zhex_ramlog, text))

static struct zhex_ramlog *const rl = (struct zhex_ramlog *)CONFIG_ZHEX_RAMLOG_ADDR;
static uint32_t dirty_from;

void zhex_cache_clean(const void *p, size_t len)
{
	uintptr_t a = ROUND_DOWN((uintptr_t)p, LINE);
	uintptr_t end = (uintptr_t)p + len;

	for (; a < end; a += LINE) {
		__asm__ volatile("dccleana(%0)" : : "r"(a) : "memory");
	}
	__asm__ volatile("syncht" ::: "memory");
	hexagon_vm_cache(hvmc_l2kill, 0, 0);
}

void zhex_ramlog_sync(void)
{
	uint32_t from = dirty_from;

	if (rl->len - from >= CAP) {
		zhex_cache_clean(rl->text, CAP);
	} else if (rl->len > from) {
		uint32_t a = from % CAP, b = rl->len % CAP;

		if (b > a) {
			zhex_cache_clean(&rl->text[a], b - a);
		} else {
			zhex_cache_clean(&rl->text[a], CAP - a);
			zhex_cache_clean(rl->text, b);
		}
	}
	dirty_from = rl->len;
	zhex_cache_clean(rl, offsetof(struct zhex_ramlog, text));
}

/* printk, stdout and the shell write from different threads */
static struct k_spinlock lock;

static void put(char c)
{
	rl->text[rl->len % CAP] = c;
	rl->len++;
}

static int ramlog_out(int c)
{
	k_spinlock_key_t key = k_spin_lock(&lock);

	put((char)c);
	if (c == '\n') {
		zhex_ramlog_sync();
	}
	k_spin_unlock(&lock, key);
	return c;
}

void zhex_ramlog_write(const void *data, size_t len)
{
	k_spinlock_key_t key = k_spin_lock(&lock);

	for (size_t i = 0; i < len; i++) {
		put(((const char *)data)[i]);
	}
	/* a prompt has no newline and must show up anyway */
	zhex_ramlog_sync();
	k_spin_unlock(&lock, key);
}

static int ramlog_init(void)
{
	rl->magic = 0;
	zhex_cache_clean(rl, sizeof(*rl));
	rl->len = 0;
	rl->dropped = 0;
	rl->heartbeat = 0;
	rl->reserved[0] = CAP;
	rl->reserved[1] = 1;	/* ring format */
	strncpy(rl->fp, CONFIG_ZHEX_FINGERPRINT, sizeof(rl->fp) - 1);
	rl->fp[sizeof(rl->fp) - 1] = '\0';
	rl->magic = ZHEX_RAMLOG_MAGIC;
	dirty_from = 0;
	zhex_ramlog_sync();

	__printk_hook_install(ramlog_out);
	__stdout_hook_install(ramlog_out);
	return 0;
}

SYS_INIT(ramlog_init, PRE_KERNEL_1, 0);
