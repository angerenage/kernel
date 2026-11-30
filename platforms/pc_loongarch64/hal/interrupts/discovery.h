#pragma once

#include <stdbool.h>

typedef bool (*loongarch64_interrupt_discovery_attempt)(void);
typedef void (*loongarch64_interrupt_discovery_reset)(void);

static inline bool loongarch64_interrupt_discover_with_fallback(loongarch64_interrupt_discovery_attempt primary,
		loongarch64_interrupt_discovery_attempt fallback, loongarch64_interrupt_discovery_reset reset) {
	if (primary == NULL || fallback == NULL || reset == NULL) return false;
	if (primary()) return true;
	reset();
	return fallback();
}
