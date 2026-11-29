#include <criterion/criterion.h>

#include "../../platforms/paging_ack.h"

Test(paging_ack, accepts_acknowledged_targets) {
	uint64_t acknowledgements[64] = {0};
	acknowledgements[1] = 7u;
	acknowledgements[5] = 7u;

	cr_assert(paging_wait_for_acknowledgements(acknowledgements, (1ull << 1u) | (1ull << 5u), 7u, 1u));
}

Test(paging_ack, ignores_stale_nontargets) {
	uint64_t acknowledgements[64] = {0};
	acknowledgements[3] = 11u;
	acknowledgements[9] = 10u;

	cr_assert(paging_wait_for_acknowledgements(acknowledgements, 1ull << 3u, 11u, 1u));
}

Test(paging_ack, exhausts_when_a_target_does_not_acknowledge) {
	uint64_t acknowledgements[64] = {0};
	acknowledgements[2] = 13u;

	cr_assert_not(paging_wait_for_acknowledgements(acknowledgements, (1ull << 2u) | (1ull << 4u), 13u, 2u));
}
