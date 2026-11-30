#include <criterion/criterion.h>

#include "../../platforms/interrupt_sync.h"
#include "../../platforms/pc_loongarch64/hal/interrupts/controller.h"
#include "../../platforms/pc_loongarch64/hal/interrupts/discovery.h"

static unsigned primary_calls;
static unsigned fallback_calls;
static unsigned reset_calls;
static bool primary_result;
static bool fallback_result;

static bool primary_discovery(void) {
	primary_calls++;
	return primary_result;
}

static bool fallback_discovery(void) {
	fallback_calls++;
	return fallback_result;
}

static void reset_discovery(void) {
	reset_calls++;
}

static void prepare_discovery(bool primary, bool fallback) {
	primary_calls = 0u;
	fallback_calls = 0u;
	reset_calls = 0u;
	primary_result = primary;
	fallback_result = fallback;
}

Test(interrupt_sync, accepts_applied_and_newer_generations) {
	uint64_t applied = 7u;

	cr_assert(interrupt_wait_for_generation(&applied, 7u, 1u));
	applied = 9u;
	cr_assert(interrupt_wait_for_generation(&applied, 8u, 1u));
}

Test(interrupt_sync, handles_generation_wrap) {
	uint64_t applied = 1u;

	cr_assert(interrupt_wait_for_generation(&applied, UINT64_MAX, 1u));
	applied = UINT64_MAX;
	cr_assert_not(interrupt_wait_for_generation(&applied, 1u, 1u));
}

Test(interrupt_sync, exhausts_when_target_does_not_apply_generation) {
	uint64_t applied = 12u;

	cr_assert_not(interrupt_wait_for_generation(&applied, 13u, 2u));
}

Test(interrupt_sync, rejects_failed_remote_kick) {
	uint64_t applied = 13u;

	cr_assert_not(interrupt_sync_remote_generation(false, &applied, 13u, 1u));
	cr_assert(interrupt_sync_remote_generation(true, &applied, 13u, 1u));
}

Test(interrupt_range, reserves_low_avec_vectors) {
	cr_assert_eq(AVEC_VECTOR_BASE, 16u);
	cr_assert_eq(AVEC_VECTOR_COUNT, 240u);
	cr_assert_eq(AVEC_VECTOR_BASE + AVEC_VECTOR_COUNT, AVEC_VECTOR_LIMIT);
}

Test(interrupt_discovery, accepts_primary_without_fallback) {
	prepare_discovery(true, false);

	cr_assert(loongarch64_interrupt_discover_with_fallback(primary_discovery, fallback_discovery, reset_discovery));
	cr_assert_eq(primary_calls, 1u);
	cr_assert_eq(fallback_calls, 0u);
	cr_assert_eq(reset_calls, 0u);
}

Test(interrupt_discovery, resets_before_accepting_fallback) {
	prepare_discovery(false, true);

	cr_assert(loongarch64_interrupt_discover_with_fallback(primary_discovery, fallback_discovery, reset_discovery));
	cr_assert_eq(primary_calls, 1u);
	cr_assert_eq(fallback_calls, 1u);
	cr_assert_eq(reset_calls, 1u);
}

Test(interrupt_discovery, rejects_unusable_firmware_sources) {
	prepare_discovery(false, false);

	cr_assert_not(loongarch64_interrupt_discover_with_fallback(primary_discovery, fallback_discovery, reset_discovery));
	cr_assert_eq(primary_calls, 1u);
	cr_assert_eq(fallback_calls, 1u);
	cr_assert_eq(reset_calls, 1u);
}
