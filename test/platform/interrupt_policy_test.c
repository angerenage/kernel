#include <criterion/criterion.h>

#include "../../platforms/interrupt_sync.h"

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
