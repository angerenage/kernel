#include <criterion/criterion.h>

#include "../../platforms/cache_range.h"

Test(cache_range, aligns_and_counts_intersecting_lines) {
	struct cache_line_range range;

	cr_assert(cache_line_range_init((void*)(uintptr_t)0x1083u, 0x80u, 64u, &range));
	cr_assert_eq(range.first, 0x1080u);
	cr_assert_eq(range.line_size, 64u);
	cr_assert_eq(range.line_count, 3u);
	cr_assert_eq(cache_line_range_address(&range, 0u), 0x1080u);
	cr_assert_eq(cache_line_range_address(&range, 2u), 0x1100u);
}

Test(cache_range, accepts_the_top_of_the_address_space_without_wrapping) {
	struct cache_line_range range;
	uintptr_t start = UINTPTR_MAX - 31u;

	cr_assert(cache_line_range_init((void*)start, 31u, 64u, &range));
	cr_assert_eq(range.line_count, 1u);
	cr_assert_eq(cache_line_range_address(&range, 0u), start & ~(uintptr_t)63u);
}

Test(cache_range, rejects_overflow_and_invalid_line_sizes) {
	struct cache_line_range range;

	cr_assert_not(cache_line_range_init((void*)(UINTPTR_MAX - 7u), 9u, 64u, &range));
	cr_assert_not(cache_line_range_init((void*)(uintptr_t)0x1000u, 1u, 48u, &range));
	cr_assert_not(cache_line_range_init(NULL, 1u, 64u, &range));
	cr_assert_not(cache_line_range_init((void*)(uintptr_t)0x1000u, 1u, 64u, NULL));
}
