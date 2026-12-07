#include "cache.h"

#include <stdint.h>

#include <hal/cache.h>
#include <hal/cpu.h>
#include <hal/hcf.h>
#include <core/cpu.h>
#include <core/lock.h>
#include <core/spinlock.h>

#include "../../cache_range.h"
#include "../../paging_ack.h"

#define AARCH64_CACHE_MAX_CPUS 64u

struct aarch64_cache_sync_request {
	size_t source_index;
	uint64_t generation;
};

static struct aarch64_cache_sync_request aarch64_cache_request;
static uint64_t aarch64_cache_ack[AARCH64_CACHE_MAX_CPUS];
static struct spinlock aarch64_cache_sync_lock = SPINLOCK_INIT_CLASS(
		"cache_sync_lock", SPINLOCK_ORDER_NONE, SPINLOCK_FLAG_IRQSAVE | SPINLOCK_FLAG_ALLOW_EXCEPTION);

static size_t aarch64_data_cache_line_size(void) {
	uint64_t ctr;
	__asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
	return (size_t)4u << ((ctr >> 16u) & 0xfu);
}

static bool aarch64_cache_sync_dma_range(void* address, size_t size, bool for_device) {
	uintptr_t start = (uintptr_t)address;
	uintptr_t first;
	uintptr_t end;
	uintptr_t limit;
	size_t line;
	if (size == 0u) return true;
	if (address == NULL || size > UINTPTR_MAX - start) return false;
	line = aarch64_data_cache_line_size();
	if (line == 0u || (line & (line - 1u)) != 0u) return false;
	end = start + size;
	first = start & ~((uintptr_t)line - 1u);
	if (end > UINTPTR_MAX - (line - 1u)) return false;
	limit = (end + line - 1u) & ~((uintptr_t)line - 1u);

	__asm__ volatile("dsb sy" : : : "memory");
	for (uintptr_t current = first; current < limit; current += line) {
		if (for_device) __asm__ volatile("dc civac, %0" : : "r"(current) : "memory");
		else __asm__ volatile("dc ivac, %0" : : "r"(current) : "memory");
	}
	__asm__ volatile("dsb sy" : : : "memory");
	return true;
}

bool hal_cache_sync_for_device(void* address, size_t size) {
	return aarch64_cache_sync_dma_range(address, size, true);
}

bool hal_cache_sync_for_cpu(void* address, size_t size) {
	return aarch64_cache_sync_dma_range(address, size, false);
}

void hal_cache_sync_executable_range(void* address, size_t size) {
	struct cache_line_range dcache_range;
	struct cache_line_range icache_range;
	uint64_t ctr;
	size_t dcache_line;
	size_t icache_line;

	__asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
	dcache_line = (size_t)4u << ((ctr >> 16u) & 0xfu);
	icache_line = (size_t)4u << (ctr & 0xfu);
	if (!cache_line_range_init(address, size, dcache_line, &dcache_range) ||
			!cache_line_range_init(address, size, icache_line, &icache_range))
		hcf();

	for (size_t index = 0u; index < dcache_range.line_count; index++) {
		uintptr_t addr = cache_line_range_address(&dcache_range, index);
		__asm__ volatile("dc cvau, %0" : : "r"(addr) : "memory");
	}
	__asm__ volatile("dsb ish" : : : "memory");
	for (size_t index = 0u; index < icache_range.line_count; index++) {
		uintptr_t addr = cache_line_range_address(&icache_range, index);
		__asm__ volatile("ic ivau, %0" : : "r"(addr) : "memory");
	}
	__asm__ volatile("dsb ish\n\tisb" : : : "memory");
}

void aarch64_cache_poll_sync(void) {
	struct cpu* cpu = cpu_current();
	uint64_t generation;
	struct irq_state state;

	if (cpu == NULL || cpu->index >= AARCH64_CACHE_MAX_CPUS) return;
	/* A scheduler SGI must not acknowledge a newer generation while this
	 * poll is suspended, then have its acknowledgement overwritten here. */
	state = irq_save_disable();
	generation = __atomic_load_n(&aarch64_cache_request.generation, __ATOMIC_ACQUIRE);
	if (generation == 0u || cpu->index == aarch64_cache_request.source_index ||
			__atomic_load_n(&aarch64_cache_ack[cpu->index], __ATOMIC_ACQUIRE) == generation) {
		irq_restore(state);
		return;
	}
	__asm__ volatile("isb" : : : "memory");
	__atomic_store_n(&aarch64_cache_ack[cpu->index], generation, __ATOMIC_RELEASE);
	irq_restore(state);
}

void hal_cache_sync_executable_range_all_cpus(void* address, size_t size) {
	const struct cpu_topology* topology;
	struct cpu* current;
	struct irq_state state;
	uint64_t targets = 0u;
	uint64_t generation;

	state = spinlock_lock_irqsave(&aarch64_cache_sync_lock);
	current = cpu_current();
	topology = cpu_topology_get();
	if (current == NULL || topology == NULL || topology->cpus == NULL || topology->cpu_count == 0u ||
			topology->cpu_count > AARCH64_CACHE_MAX_CPUS || current->index >= AARCH64_CACHE_MAX_CPUS)
		hcf();

	/* DC CVAU and IC IVAU make the cache effects visible to the Inner
	 * Shareable domain. Each other CPU still needs its own ISB. */
	hal_cache_sync_executable_range(address, size);
	generation = __atomic_load_n(&aarch64_cache_request.generation, __ATOMIC_RELAXED) + 1u;
	if (generation == 0u) generation = 1u;
	aarch64_cache_request.source_index = current->index;
	__atomic_store_n(&aarch64_cache_request.generation, generation, __ATOMIC_RELEASE);

	for (size_t i = 0u; i < topology->cpu_count; i++) {
		struct cpu* target = &topology->cpus[i];
		if (target == current || cpu_state_get(target) != CPU_STATE_ONLINE) continue;
		if (target->index >= AARCH64_CACHE_MAX_CPUS) hcf();
		targets |= 1ull << target->index;
		hal_cpu_kick(target);
	}
	/* The scheduler SGI reaches running userspace as well as parked CPUs.
	 * IRQ-disabled lock waiters still acknowledge through polling. */
	if (!paging_wait_for_acknowledgements(aarch64_cache_ack, targets, generation, PAGING_REMOTE_ACK_RELAXATION_LIMIT))
		hcf();
	spinlock_unlock_irqrestore(&aarch64_cache_sync_lock, state);
}
