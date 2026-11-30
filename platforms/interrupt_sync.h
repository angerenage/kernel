#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <core/spinlock.h>

#define INTERRUPT_REMOTE_SYNC_RELAXATION_LIMIT 10000000u

static inline bool interrupt_generation_reached(uint64_t applied, uint64_t requested) {
	return applied == requested || applied - requested < (1ull << 63u);
}

static inline bool interrupt_wait_for_generation(const uint64_t* applied, uint64_t requested, size_t relaxation_limit) {
	if (applied == NULL || relaxation_limit == 0u) return false;
	for (size_t count = 0u; count < relaxation_limit; count++) {
		if (interrupt_generation_reached(__atomic_load_n(applied, __ATOMIC_ACQUIRE), requested)) return true;
		spinlock_relax();
	}
	return false;
}

static inline bool interrupt_sync_remote_generation(
		bool kick_accepted, const uint64_t* applied, uint64_t requested, size_t relaxation_limit) {
	return kick_accepted && interrupt_wait_for_generation(applied, requested, relaxation_limit);
}
