#include <hal/paging.h>
#include <core/address_space.h>
#include <core/address_transfer.h>
#include <core/memory.h>
#include <core/pmm.h>

#include "../selftest.h"

static void kernel_selftest_address_space_demand_maps_and_releases(struct kernel_selftest_context* ctx) {
	struct memory* memory = NULL;
	struct mapping* mapping = NULL;
	uintptr_t base = 0u;
	struct hal_paging_translation translation;
	size_t granule = address_space_minimum_mapping_size(address_space_kernel());

	KERNEL_SELFTEST_ASSERT_MSG_GOTO(ctx,
			granule != 0u && granule <= SIZE_MAX / 2u && memory_create_anonymous(2u * granule, &memory),
			"Memory create failed",
			cleanup);
	KERNEL_SELFTEST_ASSERT_MSG_GOTO(ctx,
			address_space_map(address_space_kernel(),
					&(const struct address_space_mapping_request){
						.memory = memory,
						.alignment = 2u * granule,
						.guard_before = granule,
						.access = MEMORY_ACCESS_READ | MEMORY_ACCESS_WRITE,
					},
					&mapping),
			"mapping create failed",
			cleanup);
	base = mapping_address(mapping);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, base != 0u, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, !hal_paging_query(address_space_paging_space(address_space_kernel()), base, NULL), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, !address_space_resolve_fault(address_space_kernel(), base - granule, MEMORY_ACCESS_READ), cleanup);
	KERNEL_SELFTEST_ASSERT_MSG_GOTO(ctx,
			address_space_resolve_fault(address_space_kernel(), base, MEMORY_ACCESS_WRITE),
			"fault resolution failed",
			cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, hal_paging_query(address_space_paging_space(address_space_kernel()), base, &translation), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, (translation.flags & HAL_PAGE_WRITE) != 0u, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, address_space_protect(address_space_kernel(), mapping, MEMORY_ACCESS_READ), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, hal_paging_query(address_space_paging_space(address_space_kernel()), base, &translation), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, (translation.flags & HAL_PAGE_WRITE) == 0u, cleanup);

cleanup:
	if (mapping != NULL) {
		(void)address_space_unmap(address_space_kernel(), mapping);
		mapping_release(mapping);
	}
	memory_release(memory);
}

static void kernel_selftest_address_space_large_leaf_split(struct kernel_selftest_context* ctx) {
	const struct hal_paging_info* paging = hal_paging_info();
	struct hal_paging_space* space = NULL;
	uintptr_t physical = 0u;
	uintptr_t new_physical;
	struct pmm_extent allocation = {0};
	size_t large_size = 0u;
	uintptr_t virtual = 0u;
	struct hal_paging_translation translation;
	size_t free_after_create = 0u;
	bool mapped = false;
	bool active = false;

	KERNEL_SELFTEST_ASSERT_GOTO(ctx, paging != NULL, cleanup);
	for (unsigned shift = 0u; shift < sizeof(size_t) * 8u; shift++) {
		size_t candidate = (size_t)1u << shift;
		if (candidate > paging->minimum_leaf_size && (paging->leaf_size_mask & (1ull << shift)) != 0u) {
			large_size = candidate;
			break;
		}
	}
	if (large_size == 0u) return;
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, large_size <= UINTPTR_MAX / 2u, cleanup);
	virtual = (uintptr_t)large_size * 2u;
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, large_size <= SIZE_MAX / 3u, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			pmm_alloc(&(const struct pmm_alloc_request){.size = 3u * large_size, .alignment = large_size}, &allocation),
			cleanup);
	physical = allocation.address;
	new_physical = physical + large_size;
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, hal_paging_space_create(&space), cleanup);
	free_after_create = pmm_free_size();
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			hal_paging_map(space,
					&(const struct hal_paging_map_request){
						.virtual_address = virtual,
						.physical_address = physical,
						.size = large_size,
						.flags = HAL_PAGE_READ | HAL_PAGE_WRITE,
						.memory_type = MEMORY_TYPE_NORMAL,
					}),
			cleanup);
	mapped = true;
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, hal_paging_activate(space), cleanup);
	active = true;
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, !hal_paging_space_destroy(space), cleanup);
	*(volatile uint64_t*)virtual = 0x123456789abcdef0ull;
	*(volatile uint64_t*)(virtual + paging->minimum_leaf_size) = 0x1122334455667788ull;
	*(volatile uint64_t*)(virtual + large_size - sizeof(uint64_t)) = 0x0fedcba987654321ull;
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, *(volatile uint64_t*)(physical + mm_info.direct_map_offset) == 0x123456789abcdef0ull, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			*(volatile uint64_t*)(physical + large_size - sizeof(uint64_t) + mm_info.direct_map_offset) ==
					0x0fedcba987654321ull,
			cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, hal_paging_activate(hal_paging_kernel_space()), cleanup);
	active = false;
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, hal_paging_query(space, virtual + paging->minimum_leaf_size, &translation), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.physical_address == physical + paging->minimum_leaf_size, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.leaf_size == large_size, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			hal_paging_remap(space,
					&(const struct hal_paging_remap_request){
						.virtual_address = virtual + paging->minimum_leaf_size,
						.physical_address = new_physical + paging->minimum_leaf_size,
						.size = paging->minimum_leaf_size,
					}),
			cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, hal_paging_query(space, virtual + paging->minimum_leaf_size, &translation), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.physical_address == new_physical + paging->minimum_leaf_size, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.leaf_size == paging->minimum_leaf_size, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.flags == (HAL_PAGE_READ | HAL_PAGE_WRITE), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.memory_type == MEMORY_TYPE_NORMAL, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, hal_paging_activate(space), cleanup);
	active = true;
	*(volatile uint64_t*)(virtual + paging->minimum_leaf_size) = 0x8877665544332211ull;
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, hal_paging_activate(hal_paging_kernel_space()), cleanup);
	active = false;
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			*(volatile uint64_t*)(new_physical + paging->minimum_leaf_size + mm_info.direct_map_offset) ==
					0x8877665544332211ull,
			cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			*(volatile uint64_t*)(physical + paging->minimum_leaf_size + mm_info.direct_map_offset) ==
					0x1122334455667788ull,
			cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			hal_paging_protect(space, virtual + paging->minimum_leaf_size, paging->minimum_leaf_size, HAL_PAGE_READ),
			cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, hal_paging_query(space, virtual + paging->minimum_leaf_size, &translation), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.leaf_size == paging->minimum_leaf_size, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, (translation.flags & HAL_PAGE_WRITE) == 0u, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, hal_paging_unmap(space, virtual + 2u * paging->minimum_leaf_size, paging->minimum_leaf_size), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, !hal_paging_query(space, virtual + 2u * paging->minimum_leaf_size, NULL), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			!hal_paging_remap(space,
					&(const struct hal_paging_remap_request){
						.virtual_address = virtual + paging->minimum_leaf_size,
						.physical_address = new_physical + 4u * paging->minimum_leaf_size,
						.size = 2u * paging->minimum_leaf_size,
					}),
			cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, hal_paging_query(space, virtual + paging->minimum_leaf_size, &translation), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.physical_address == new_physical + paging->minimum_leaf_size, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.flags == HAL_PAGE_READ, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.memory_type == MEMORY_TYPE_NORMAL, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			!hal_paging_protect(space,
					virtual + paging->minimum_leaf_size,
					2u * paging->minimum_leaf_size,
					HAL_PAGE_READ | HAL_PAGE_WRITE),
			cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, hal_paging_query(space, virtual + paging->minimum_leaf_size, &translation), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.flags == HAL_PAGE_READ, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, !hal_paging_unmap(space, virtual, large_size), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, hal_paging_unmap(space, virtual, 2u * paging->minimum_leaf_size), cleanup);
	if (large_size > 3u * paging->minimum_leaf_size) {
		KERNEL_SELFTEST_ASSERT_GOTO(ctx,
				hal_paging_unmap(
						space, virtual + 3u * paging->minimum_leaf_size, large_size - 3u * paging->minimum_leaf_size),
				cleanup);
	}
	mapped = false;
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, pmm_free_size() == free_after_create, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			hal_paging_map(space,
					&(const struct hal_paging_map_request){
						.virtual_address = virtual,
						.physical_address = physical,
						.size = paging->minimum_leaf_size,
						.flags = HAL_PAGE_READ | HAL_PAGE_WRITE,
						.memory_type = MEMORY_TYPE_NORMAL,
					}),
			cleanup);
	mapped = true;
	size_t free_before = pmm_free_size();
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			!hal_paging_map(space,
					&(const struct hal_paging_map_request){
						.virtual_address = virtual - large_size + paging->minimum_leaf_size,
						.physical_address = physical + paging->minimum_leaf_size,
						.size = large_size,
						.flags = HAL_PAGE_READ | HAL_PAGE_WRITE,
						.memory_type = MEMORY_TYPE_NORMAL,
					}),
			cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, pmm_free_size() == free_before, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, !hal_paging_query(space, virtual - large_size + paging->minimum_leaf_size, NULL), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, hal_paging_query(space, virtual, &translation), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.physical_address == physical, cleanup);

cleanup:
	if (active) (void)hal_paging_activate(hal_paging_kernel_space());
	if (mapped) (void)hal_paging_unmap(space, virtual, large_size);
	if (space != NULL) (void)hal_paging_space_destroy(space);
	if (allocation.size != 0u) (void)pmm_free(allocation);
}

static void kernel_selftest_address_space_process_space_rejects_kernel_mutation(struct kernel_selftest_context* ctx) {
	const struct hal_paging_info* paging = hal_paging_info();
	struct hal_paging_space* space = NULL;
	struct hal_paging_translation before;
	struct hal_paging_translation after;
	uintptr_t virtual;
	bool kernel_present_before;
	bool process_present;
	bool kernel_present_after;

	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			paging != NULL && paging->minimum_leaf_size != 0u && paging->minimum_leaf_size <= UINTPTR_MAX / 2u,
			cleanup);
	virtual = UINTPTR_MAX - 2u * paging->minimum_leaf_size + 1u;
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, hal_paging_space_create(&space), cleanup);
	kernel_present_before = hal_paging_query(hal_paging_kernel_space(), virtual, &before);
	process_present = hal_paging_query(space, virtual, &after);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, kernel_present_before == process_present, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, !kernel_present_before || before.physical_address == after.physical_address, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, !hal_paging_protect(space, virtual, paging->minimum_leaf_size, HAL_PAGE_READ), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, !hal_paging_unmap(space, virtual, paging->minimum_leaf_size), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			!hal_paging_remap(space,
					&(const struct hal_paging_remap_request){
						.virtual_address = virtual,
						.physical_address = 0u,
						.size = paging->minimum_leaf_size,
					}),
			cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			!hal_paging_map(space,
					&(const struct hal_paging_map_request){
						.virtual_address = virtual,
						.physical_address = 0u,
						.size = paging->minimum_leaf_size,
						.flags = HAL_PAGE_READ,
						.memory_type = MEMORY_TYPE_NORMAL,
					}),
			cleanup);
	kernel_present_after = hal_paging_query(hal_paging_kernel_space(), virtual, &after);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			kernel_present_before == kernel_present_after &&
					(!kernel_present_before ||
							(before.physical_address == after.physical_address && before.flags == after.flags &&
									before.memory_type == after.memory_type)),
			cleanup);

cleanup:
	if (space != NULL) (void)hal_paging_space_destroy(space);
}

static void kernel_selftest_address_space_new_kernel_root_is_shared(struct kernel_selftest_context* ctx) {
#if defined(PLATFORM_PC_X86_64) || defined(PLATFORM_PC_RISCV64)
	const struct hal_paging_info* paging = hal_paging_info();
	struct hal_paging_space* space = NULL;
	struct pmm_extent allocation = {0};
	uintptr_t virtual = 0u;
	size_t root_span = 0u;
	bool mapped = false;

	KERNEL_SELFTEST_ASSERT_GOTO(ctx, paging != NULL && paging->minimum_leaf_size != 0u, cleanup);
#if defined(PLATFORM_PC_X86_64)
	root_span = (size_t)1u << 39u;
#else
	for (unsigned shift = 0u; shift < sizeof(size_t) * 8u; shift++)
		if ((paging->leaf_size_mask & (1ull << shift)) != 0u) root_span = (size_t)1u << shift;
#endif
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, root_span != 0u, cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(
			ctx, pmm_alloc(&(const struct pmm_alloc_request){.size = paging->minimum_leaf_size}, &allocation), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, hal_paging_space_create(&space), cleanup);
	for (size_t index = 1u; index < 32u && index <= (UINTPTR_MAX - mm_info.direct_map_offset) / root_span; index++) {
		uintptr_t candidate = mm_info.direct_map_offset + index * root_span;
		if (hal_paging_query(hal_paging_kernel_space(), candidate, NULL)) continue;
		if (!hal_paging_map(hal_paging_kernel_space(),
					&(const struct hal_paging_map_request){
						.virtual_address = candidate,
						.physical_address = allocation.address,
						.size = paging->minimum_leaf_size,
						.flags = HAL_PAGE_READ | HAL_PAGE_WRITE | HAL_PAGE_GLOBAL,
						.memory_type = MEMORY_TYPE_NORMAL,
					}))
			continue;
		virtual = candidate;
		mapped = true;
		break;
	}
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, mapped, cleanup);
	struct hal_paging_translation translation;
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, hal_paging_query(space, virtual, &translation), cleanup);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx, translation.physical_address == allocation.address, cleanup);

cleanup:
	if (mapped) (void)hal_paging_unmap(hal_paging_kernel_space(), virtual, paging->minimum_leaf_size);
	if (space != NULL) (void)hal_paging_space_destroy(space);
	if (allocation.size != 0u) (void)pmm_free(allocation);
#else
	(void)ctx;
#endif
}

static void kernel_selftest_address_space_fault_in_covers_requested_range(struct kernel_selftest_context* ctx) {
	struct address_space* space = address_space_kernel();
	struct memory* memory = NULL;
	struct mapping* mapping = NULL;
	size_t granule = address_space_minimum_mapping_size(space);
	uintptr_t base = 0u;

	KERNEL_SELFTEST_ASSERT_MSG_GOTO(ctx,
			granule != 0u && granule <= SIZE_MAX / 3u && memory_create_anonymous(3u * granule, &memory),
			"Memory create failed",
			cleanup);
	KERNEL_SELFTEST_ASSERT_MSG_GOTO(ctx,
			address_space_map(space,
					&(const struct address_space_mapping_request){
						.memory = memory,
						.alignment = granule,
						.access = MEMORY_ACCESS_READ | MEMORY_ACCESS_WRITE,
					},
					&mapping),
			"mapping create failed",
			cleanup);
	base = mapping_address(mapping);
	KERNEL_SELFTEST_ASSERT_GOTO(ctx,
			address_space_validate_range(
					space, base, 3u * granule, ADDRESS_TRANSFER_WRITE | ADDRESS_TRANSFER_FAULT_IN) ==
					ADDRESS_TRANSFER_OK,
			cleanup);
	for (size_t offset = 0u; offset < 3u * granule; offset += granule) {
		KERNEL_SELFTEST_ASSERT_GOTO(
				ctx, hal_paging_query(address_space_paging_space(space), base + offset, NULL), cleanup);
	}

cleanup:
	if (mapping != NULL) {
		(void)address_space_unmap(space, mapping);
		mapping_release(mapping);
	}
	memory_release(memory);
}

static const struct kernel_selftest_case kernel_address_space_selftests[] = {
	{.name = "demand_maps_and_releases", .run = kernel_selftest_address_space_demand_maps_and_releases},
	{.name = "large_leaf_split", .run = kernel_selftest_address_space_large_leaf_split},
	{.name = "process_space_rejects_kernel_mutation",
		.run = kernel_selftest_address_space_process_space_rejects_kernel_mutation},
	{.name = "new_kernel_root_is_shared", .run = kernel_selftest_address_space_new_kernel_root_is_shared},
	{.name = "fault_in_covers_requested_range", .run = kernel_selftest_address_space_fault_in_covers_requested_range},
};

const struct kernel_selftest_suite kernel_address_space_selftest_suite = {
	.name = "address_space",
	.cases = kernel_address_space_selftests,
	.case_count = sizeof(kernel_address_space_selftests) / sizeof(kernel_address_space_selftests[0]),
};
