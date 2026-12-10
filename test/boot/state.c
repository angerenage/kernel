#include <criterion/criterion.h>

#include "../../boot/limine/requests.h"
#include "test_support.h"

Test(boot_state, failed_initialization_does_not_publish_partial_boot_state) {
	struct boot_address_space address_space = {0};

	boot_test_configure_valid_base();
	boot_test_configure_module_count(65u);

	cr_assert_not(boot_init());
	cr_assert_null(boot_info_get());
	cr_assert_not(
			boot_address_space_get(&address_space), "failed initialization exposed a partial address-space snapshot");
}

Test(boot_state, successful_initialization_publishes_a_coherent_snapshot) {
	struct boot_address_space address_space = {0};
	const struct boot_info* info;
	static struct limine_tsc_frequency_response tsc_response = {.frequency = 2400000000u};

	boot_test_configure_valid_base();
	tsc_frequency_req.response = &tsc_response;
	cr_assert(boot_init());
	info = boot_info_get();
	cr_assert_not_null(info);

	cr_assert_not_null(info->memory_map);
	cr_assert_eq(info->memory_map_count, 1u);
	cr_assert_eq(info->memory_map[0].base, 0x100000u);
	cr_assert_eq(info->memory_map[0].length, 0x400000u);
	cr_assert_eq(info->memory_map[0].type, MEM_RANGE_USABLE);
	cr_assert_eq(info->monotonic_counter_frequency_hz, 2400000000u);

	cr_assert(boot_address_space_get(&address_space));
	cr_assert_eq(address_space.direct_map_offset, 0xffff800000000000ull);
	cr_assert_eq(address_space.kernel_physical_base, 0x200000u);
	cr_assert_eq(address_space.kernel_virtual_base, 0xffffffff80000000ull);
}

Test(boot_state, successful_initialization_is_idempotent) {
	const struct boot_info* before;
	const struct boot_info* after;

	boot_test_configure_valid_base();
	cr_assert(boot_init());
	before = boot_info_get();

	hhdm_req.response = NULL;
	exec_addr_req.response = NULL;
	memmap_req.response = NULL;

	cr_assert(boot_init());
	after = boot_info_get();
	cr_assert_eq(after, before);
	cr_assert_eq(after->direct_map_offset, before->direct_map_offset);
	cr_assert_eq(after->kernel_physical_base, before->kernel_physical_base);
	cr_assert_eq(after->kernel_virtual_base, before->kernel_virtual_base);
}

Test(boot_state, acpi_memory_types_share_one_classification) {
	static const uint64_t types[] = {
		LIMINE_MEMMAP_ACPI_RECLAIMABLE,
		LIMINE_MEMMAP_ACPI_NVS,
	};

	for (size_t index = 0u; index < sizeof(types) / sizeof(types[0]); index++) {
		const struct boot_info* info;

		boot_test_configure_valid_base();
		boot_test_configure_memory_type(types[index]);
		cr_assert(boot_init());
		info = boot_info_get();
		cr_assert_not_null(info->memory_map);
		cr_assert_eq(info->memory_map_count, 1u);
		cr_assert_eq(info->memory_map[0].type, MEM_RANGE_ACPI);
	}
}

Test(boot_state, optional_boot_resources_are_validated_and_published) {
	static uint8_t rsdp[36];
	static uint8_t dtb[40] = {0xd0u, 0x0du, 0xfeu, 0xedu, 0u, 0u, 0u, 40u};
	static uint8_t framebuffer_memory[4096];
	static struct limine_rsdp_response rsdp_response;
	static struct limine_dtb_response dtb_response;
	static struct limine_framebuffer framebuffer;
	static struct limine_framebuffer* framebuffers[1];
	static struct limine_framebuffer_response framebuffer_response;
	struct boot_framebuffer captured;
	const struct boot_info* info;

	boot_test_configure_valid_base();
	rsdp_response.address = rsdp;
	dtb_response.dtb_ptr = dtb;
	framebuffer = (struct limine_framebuffer){
		.address = framebuffer_memory,
		.width = 32u,
		.height = 16u,
		.pitch = 128u,
		.bpp = 32u,
		.memory_model = LIMINE_FRAMEBUFFER_RGB,
		.red_mask_size = 8u,
		.red_mask_shift = 16u,
		.green_mask_size = 8u,
		.green_mask_shift = 8u,
		.blue_mask_size = 8u,
		.blue_mask_shift = 0u,
	};
	framebuffers[0] = &framebuffer;
	framebuffer_response = (struct limine_framebuffer_response){.framebuffer_count = 1u, .framebuffers = framebuffers};
	rsdp_req.response = &rsdp_response;
	dtb_req.response = &dtb_response;
	fb_req.response = &framebuffer_response;

	cr_assert(boot_init());
	info = boot_info_get();
	cr_assert_eq(info->rsdp_address, (uintptr_t)rsdp);
	cr_assert_eq(info->dtb_address, (uintptr_t)dtb);
	cr_assert(boot_framebuffer_get(&captured));
	cr_assert_eq(captured.address, framebuffer_memory);
	cr_assert_eq(captured.pitch, 128u);
	cr_assert_eq(captured.memory_model, LIMINE_FRAMEBUFFER_RGB);
	cr_assert_eq(captured.red_mask_shift, 16u);
}

Test(boot_state, boot_time_is_published_when_limine_supplies_it) {
	static struct limine_date_at_boot_response date_response = {.timestamp = 1796862271};
	const struct boot_info* info;

	boot_test_configure_valid_base();
	date_at_boot_req.response = &date_response;

	cr_assert(boot_init());
	info = boot_info_get();
	cr_assert(info->boot_time_available);
	cr_assert_eq(info->boot_time_unix_seconds, date_response.timestamp);
}
