/*
 * Tell Linux the ADSP is up: find our outbound SMP2P item in SMEM (item
 * 443 in the apps<->adsp partition; a stock firmware run leaves it in
 * place, otherwise allocate it under the SMEM hardware mutex as Linux
 * qcom_smem_alloc_private does), take the "ready" bit low then high so the
 * host sees a rising edge whatever the previous image left there, and
 * raise the LPASS->APPS SMP2P interrupt after each write: bit 6 of
 * LPASS_QDSP6SS_IPC drives q6ss_irq_out[6] = lpass_irq_out_apcs[2],
 * GIC SPI 279 (the smp2p-adsp interrupt).
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/sys/printk.h>
#include <string.h>
#include <ramlog.h>
#include <hexagon_vm.h>

#define SMEM_BASE		0x46000000U
#define SMEM_SIZE		0x00200000U
#define SMEM_TOC_MAGIC		0x434f5424U	/* "$TOC" */
#define SMEM_PART_MAGIC		0x54525024U	/* "$PRT" */
#define SMEM_CANARY		0xa5a5U
#define SMP2P_MAGIC		0x504d5324U	/* "$SMP" */
#define SMP2P_ITEM_ADSP_OUT	443U
#define HOST_APPS		0U
#define HOST_ADSP		2U

#define LPASS_QDSP6SS_IPC	0x0a488000U
#define IPC_APSS_SMP2P		BIT(6)

#define SMP2P_READY		BIT(1)
#define SMP2P_STOP_ACK		BIT(3)
#define SMP2P_STOP		BIT(0)	/* in the apps "master-kernel" entry */
#define SMP2P_ITEM_APPS_OUT	429U
#define SMP2P_MAX_ENTRY		16U
#define SMP2P_ITEM_SIZE		(24U + SMP2P_MAX_ENTRY * 20U)

/* TCSR mutex (smem hwlocks = <&tcsr_mutex 3>), 0x1000 stride */
#define TCSR_MUTEX_BASE		0x00340000U
#define SMEM_MUTEX		3U
#define MUTEX_ID		2U	/* any non-zero owner id other than the apps' 1 */

struct ptable_entry {
	uint32_t offset;
	uint32_t size;
	uint32_t flags;
	uint16_t host0;
	uint16_t host1;
	uint32_t cacheline;
	uint32_t reserved[7];
} __packed;

struct ptable {
	uint32_t magic;
	uint32_t version;
	uint32_t num_entries;
	uint32_t reserved[5];
	struct ptable_entry entry[];
} __packed;

struct part_header {
	uint32_t magic;
	uint16_t host0;
	uint16_t host1;
	uint32_t size;
	uint32_t offset_free_uncached;
	uint32_t offset_free_cached;
	uint32_t reserved[3];
} __packed;

struct private_entry {
	uint16_t canary;
	uint16_t item;
	uint32_t size;
	uint16_t padding_data;
	uint16_t padding_hdr;
	uint32_t reserved;
} __packed;

struct smp2p_item {
	uint32_t magic;
	uint32_t version_features;
	uint16_t local_pid;
	uint16_t remote_pid;
	uint16_t total_entries;
	uint16_t valid_entries;
	uint32_t flags;
	struct {
		char name[16];
		uint32_t value;
	} entries[];
} __packed;

static volatile struct smp2p_item *cur;
static volatile uint32_t *slave;
static volatile struct part_header *stop_part;
static K_SEM_DEFINE(ready_sem, 0, 1);

static void ring(void)
{
	if (cur != NULL) {
		zhex_cache_clean((const void *)cur, SMP2P_ITEM_SIZE);
	}
	__asm__ volatile("syncht" ::: "memory");
	*(volatile uint32_t *)LPASS_QDSP6SS_IPC = IPC_APSS_SMP2P;
	__asm__ volatile("syncht" ::: "memory");
}

static volatile uint32_t *const smem_mutex =
	(volatile uint32_t *)(TCSR_MUTEX_BASE + SMEM_MUTEX * 0x1000U);

static bool lock_smem(void)
{
	for (int i = 0; i < 100000; i++) {
		*smem_mutex = MUTEX_ID;
		__asm__ volatile("syncht" ::: "memory");
		if (*smem_mutex == MUTEX_ID) {
			return true;
		}
		k_busy_wait(10);
	}
	return false;
}

static void unlock_smem(void)
{
	__asm__ volatile("syncht" ::: "memory");
	*smem_mutex = 0;
}

static volatile struct part_header *find_partition(void)
{
	const volatile struct ptable *pt =
		(const volatile struct ptable *)(SMEM_BASE + SMEM_SIZE - 0x1000U);

	if (pt->magic != SMEM_TOC_MAGIC) {
		printk("zhex smp2p: no SMEM ptable (magic %08x)\n", pt->magic);
		return NULL;
	}
	for (uint32_t i = 0; i < pt->num_entries && i < 32; i++) {
		const volatile struct ptable_entry *e = &pt->entry[i];
		volatile struct part_header *ph =
			(volatile struct part_header *)(SMEM_BASE + e->offset);

		if (!((e->host0 == HOST_APPS && e->host1 == HOST_ADSP) ||
		      (e->host0 == HOST_ADSP && e->host1 == HOST_APPS))) {
			continue;
		}
		if (ph->magic != SMEM_PART_MAGIC) {
			printk("zhex smp2p: bad partition magic %08x\n", ph->magic);
			return NULL;
		}
		return ph;
	}
	printk("zhex smp2p: no apps-adsp partition\n");
	return NULL;
}

static volatile void *find_smem(volatile struct part_header *ph, uint16_t id)
{
	uintptr_t p = (uintptr_t)ph;
	uintptr_t it = p + sizeof(struct part_header);
	uintptr_t end = p + ph->offset_free_uncached;

	while (it < end) {
		const volatile struct private_entry *pe = (const volatile struct private_entry *)it;

		if (pe->canary != SMEM_CANARY) {
			printk("zhex smp2p: bad canary at %08lx\n", (unsigned long)it);
			return NULL;
		}
		if (pe->item == id) {
			return (volatile void *)(it + sizeof(*pe) + pe->padding_hdr);
		}
		it += sizeof(*pe) + pe->padding_hdr + pe->size;
	}
	return NULL;
}

/* Allocate and initialise our outbound item; caller holds the SMEM mutex. */
static volatile struct smp2p_item *find_item(volatile struct part_header *ph)
{
	return (volatile struct smp2p_item *)find_smem(ph, SMP2P_ITEM_ADSP_OUT);
}

static volatile struct smp2p_item *alloc_item(volatile struct part_header *ph)
{
	uint32_t size = ROUND_UP(SMP2P_ITEM_SIZE, 8U);
	uint32_t need = sizeof(struct private_entry) + size;
	uintptr_t at = (uintptr_t)ph + ph->offset_free_uncached;

	if (ph->offset_free_uncached + need > ph->offset_free_cached) {
		printk("zhex smp2p: partition full (%u + %u > %u)\n", ph->offset_free_uncached,
		       need, ph->offset_free_cached);
		return NULL;
	}
	volatile struct private_entry *pe = (volatile struct private_entry *)at;
	volatile struct smp2p_item *in = (volatile struct smp2p_item *)(at + sizeof(*pe));

	for (uint32_t i = 0; i < size / 4U; i++) {
		((volatile uint32_t *)in)[i] = 0;
	}
	in->version_features = 1U;	/* version 1, no features */
	in->local_pid = HOST_ADSP;
	in->remote_pid = HOST_APPS;
	in->total_entries = SMP2P_MAX_ENTRY;
	in->valid_entries = 1;
	const char name[] = "slave-kernel";

	for (uint32_t k = 0; k < sizeof(name); k++) {
		in->entries[0].name[k] = name[k];
	}
	in->entries[0].value = 0;
	in->magic = SMP2P_MAGIC;

	pe->item = SMP2P_ITEM_ADSP_OUT;
	pe->size = size;
	pe->padding_data = size - SMP2P_ITEM_SIZE;
	pe->padding_hdr = 0;
	pe->reserved = 0;
	pe->canary = SMEM_CANARY;
	__asm__ volatile("syncht" ::: "memory");
	ph->offset_free_uncached += need;
	zhex_cache_clean((const void *)pe, need);
	zhex_cache_clean((const void *)ph, sizeof(*ph));
	printk("zhex smp2p: allocated item %u at %08lx\n", SMP2P_ITEM_ADSP_OUT, (unsigned long)in);
	return in;
}

static int smp2p_ready(void)
{
	volatile struct part_header *ph = find_partition();
	volatile struct smp2p_item *in;

	if (ph == NULL) {
		return 0;
	}
	in = find_item(ph);
	if (in == NULL) {
		if (!lock_smem()) {
			printk("zhex smp2p: SMEM mutex busy\n");
			return 0;
		}
		in = find_item(ph);
		if (in == NULL) {
			in = alloc_item(ph);
		}
		unlock_smem();
		if (in == NULL) {
			return 0;
		}
	} else {
		printk("zhex smp2p: reusing item %u\n", SMP2P_ITEM_ADSP_OUT);
	}
	if (in->magic != SMP2P_MAGIC) {
		printk("zhex smp2p: item magic %08x\n", in->magic);
		return 0;
	}
	cur = in;
	printk("zhex smp2p: item at %08lx ver/feat %08x pids %u->%u entries %u/%u flags %08x\n",
	       (unsigned long)in, in->version_features, in->local_pid, in->remote_pid,
	       in->valid_entries, in->total_entries, in->flags);
	for (uint32_t i = 0; i < in->valid_entries && i < 16; i++) {
		char name[17];

		for (int k = 0; k < 16; k++) {
			name[k] = in->entries[i].name[k];
		}
		name[16] = '\0';
		printk("zhex smp2p: entry %u \"%s\" = %08x\n", i, name, in->entries[i].value);
		if (strcmp(name, "slave-kernel") != 0) {
			continue;
		}
		printk("zhex smp2p: slave-kernel was %08x, pids %u->%u\n",
		       in->entries[i].value, in->local_pid, in->remote_pid);
		/* Linux reports a change only against the last value it read.
		 * After another firmware left ready set, it must see the low
		 * state first; keep it low and ring until well after the write
		 * is visible, then raise it and ring again.
		 */
		in->entries[i].value = 0;
		(void)in->entries[i].value;
		for (int r = 0; r < 20; r++) {
			ring();
			k_msleep(20);
		}
		in->entries[i].value = SMP2P_READY;
		printk("zhex smp2p: slave-kernel now %08x\n", in->entries[i].value);
		for (int r = 0; r < 5; r++) {
			ring();
			k_msleep(20);
		}
		printk("zhex smp2p: ready raised\n");
		slave = &in->entries[i].value;
		stop_part = ph;
		k_sem_give(&ready_sem);
		return 0;
	}
	printk("zhex smp2p: no slave-kernel entry (%u valid)\n", in->valid_entries);
	return 0;
}

/*
 * Stop handshake: Linux sets "stop" in its master-kernel entry (item 429)
 * and waits for our stop-ack before the PAS halts the core. Poll it (the
 * apps->ADSP doorbell is not routed to the guest) with the line
 * invalidated, since Linux's writes would otherwise hit stale L2 data.
 */
static void stop_ack_thread(void *a, void *b, void *c)
{
	volatile struct smp2p_item *out = NULL;
	volatile uint32_t *stop = NULL;

	k_sem_take(&ready_sem, K_FOREVER);
	for (;;) {
		k_msleep(20);
		if (out == NULL) {
			out = (volatile struct smp2p_item *)find_smem(stop_part, SMP2P_ITEM_APPS_OUT);
			if (out == NULL) {
				continue;
			}
		}
		hexagon_vm_cache(hvmc_dccleaninva, (uint32_t)(uintptr_t)out, 0x200);
		hexagon_vm_cache(hvmc_l2kill, 0, 0);
		if (stop == NULL) {
			for (uint32_t i = 0; i < out->valid_entries && i < 16; i++) {
				if (out->entries[i].name[0] == 'm' && out->entries[i].name[1] == 'a') {
					stop = &out->entries[i].value;
				}
			}
			continue;
		}
		if (*stop & SMP2P_STOP) {
			*slave |= SMP2P_STOP_ACK;
			printk("zhex smp2p: stop requested, stop-ack raised\n");
			ring();
			return;
		}
	}
}

K_THREAD_DEFINE(zhex_stop_ack, 1024, stop_ack_thread, NULL, NULL, NULL, 2, 0, 0);

SYS_INIT(smp2p_ready, APPLICATION, 0);
