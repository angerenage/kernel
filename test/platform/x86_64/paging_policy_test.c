#include <stdint.h>

#include <criterion/criterion.h>

#include "../../../platforms/pc_x86_64/hal/iommu/amd_policy.h"
#include "../../../platforms/pc_x86_64/hal/paging_policy.h"

Test(x86_64_paging_policy, accepts_write_back_at_normal_pat_index) {
	uint64_t pat = UINT64_C(0x0000000000000006);

	cr_assert(x86_pat_normal_memory_supported(true, pat));
	cr_assert_eq(x86_pat_entry(pat, 0u), X86_PAT_WB);
}

Test(x86_64_paging_policy, amd_hats_accepts_supported_levels_and_rejects_reserved_encoding) {
	uint8_t levels = 0u;
	cr_assert(x86_amd_iommu_host_levels(0u, &levels));
	cr_assert_eq(levels, 4u);
	cr_assert(x86_amd_iommu_host_levels(2ull << AMD_IOMMU_EFR_HATS_SHIFT, &levels));
	cr_assert_eq(levels, 6u);
	cr_assert_not(x86_amd_iommu_host_levels(3ull << AMD_IOMMU_EFR_HATS_SHIFT, &levels));
}

Test(x86_64_paging_policy, rejects_non_write_back_normal_pat_index) {
	cr_assert_not(x86_pat_normal_memory_supported(true, UINT64_C(0x0000000000000000)));
	cr_assert_not(x86_pat_normal_memory_supported(true, UINT64_C(0x0000000000000001)));
}

Test(x86_64_paging_policy, permits_legacy_normal_encoding_without_pat) {
	cr_assert(x86_pat_normal_memory_supported(false, UINT64_MAX));
}
