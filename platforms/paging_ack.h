#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <core/spinlock.h>

#define PAGING_REMOTE_ACK_RELAXATION_LIMIT 10000000u

static inline bool paging_wait_for_acknowledgements(
		const uint64_t* acknowledgements, uint64_t targets, uint64_t generation, size_t relaxation_limit) {
	if (acknowledgements == NULL || generation == 0u || relaxation_limit == 0u) return false;
	for (size_t count = 0u; count < relaxation_limit; count++) {
		uint64_t pending = targets;
		while (pending != 0u) {
			unsigned index = (unsigned)__builtin_ctzll(pending);
			if (__atomic_load_n(&acknowledgements[index], __ATOMIC_ACQUIRE) == generation) pending &= ~(1ull << index);
			else break;
		}
		if (pending == 0u) return true;
		spinlock_relax();
	}
	return false;
}
