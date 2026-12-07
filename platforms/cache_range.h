#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct cache_line_range {
	uintptr_t first;
	size_t line_size;
	size_t line_count;
};

static inline bool cache_line_range_init(
		void* address, size_t size, size_t line_size, struct cache_line_range* out_range) {
	uintptr_t start = (uintptr_t)address;
	uintptr_t first;
	size_t leading;
	size_t span;

	if (out_range == NULL || line_size == 0u || (line_size & (line_size - 1u)) != 0u) return false;
	if ((address == NULL && size != 0u) || size > UINTPTR_MAX - start) return false;
	first = start & ~((uintptr_t)line_size - 1u);
	leading = (size_t)(start - first);
	span = size + leading;
	*out_range = (struct cache_line_range){
		.first = first,
		.line_size = line_size,
		.line_count = span / line_size + (span % line_size != 0u ? 1u : 0u),
	};
	return true;
}

static inline uintptr_t cache_line_range_address(const struct cache_line_range* range, size_t index) {
	return range->first + index * range->line_size;
}
