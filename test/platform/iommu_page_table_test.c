#include <stddef.h>
#include <stdint.h>

#include <core/mm.h>
#include <core/pmm.h>

#include <criterion/criterion.h>

#include "../../platforms/iommu_page_table.h"

extern void hal_paging_mock_mmio_reset(size_t fail_after);
extern size_t hal_paging_mock_mmio_mapping_count(void);
extern bool dma_test_init_pmm(void);
extern void mock_cache_reset(void);
extern size_t mock_cache_dma_device_sync_count(void);

Test(iommu_page_table, mmio_mapping_rolls_back_a_partial_prefix) {
	mm_info.direct_map_offset = (uintptr_t)0x10000000u;
	hal_paging_mock_mmio_reset(1u);

	cr_assert_not(iommu_pt_map_mmio((uintptr_t)0x200000u, 8192u));
	cr_assert_eq(hal_paging_mock_mmio_mapping_count(), 0u);
}

Test(iommu_page_table, mmio_mapping_keeps_a_complete_interval) {
	mm_info.direct_map_offset = (uintptr_t)0x10000000u;
	hal_paging_mock_mmio_reset(2u);

	cr_assert(iommu_pt_map_mmio((uintptr_t)0x200000u, 8192u));
	cr_assert_eq(hal_paging_mock_mmio_mapping_count(), 2u);
}

Test(iommu_page_table, space_creation_publishes_the_empty_root_for_device_walks) {
	struct hal_iommu_space_state space = {0};
	const struct iommu_pt_format format = {
		.kind = IOMMU_PT_INTEL_VTD,
		.address_mask = UINT64_MAX & ~UINT64_C(0xfff),
		.leaf_size_mask = UINT64_C(1) << 12u,
		.levels = 3u,
		.io_address_bits = 39u,
		.physical_address_bits = 48u,
	};

	cr_assert(dma_test_init_pmm());
	mock_cache_reset();
	cr_assert(iommu_pt_space_init(&format, 1u, 1u, &space));
	cr_assert_gt(mock_cache_dma_device_sync_count(), 0u);
	iommu_pt_space_deinit(&format, &space);
}
