#include <test_memory.h>

#include "test_support.h"

Test(elf_loader_segments, loads_file_bytes_zeros_bss_and_applies_final_permissions) {
	struct elf_test_image image;
	struct boot_module module;
	struct kernel_elf_process loaded = {0};
	struct address_space* space;
	uint8_t bytes[64];
	const uint64_t file_offset = TEST_MAPPING_GRANULE;
	const uint64_t vaddr = TEST_MAPPING_GRANULE + 4u * (uint64_t)TEST_MAPPING_GRANULE;
	elf_test_init_environment();
	elf_test_image_init(&image, 1u);
	elf_test_header(&image)->entry = vaddr;
	elf_test_set_load(&image, 0u, file_offset, vaddr, 32u, sizeof(bytes), ELF_TEST_PF_R | ELF_TEST_PF_X);
	for (size_t i = 0u; i < 32u; i++) image.bytes[file_offset + i] = (uint8_t)(0x40u + i);
	module = elf_test_module(&image);
	cr_assert_eq(kernel_elf_load_process(&module, "valid", process_domain_root(), &loaded), KERNEL_ELF_LOAD_OK);
	cr_assert_not_null(loaded.process);
	cr_assert_eq(loaded.entry, (uintptr_t)vaddr);
	cr_assert_neq(loaded.heap_base, 0u);
	cr_assert_eq(loaded.heap_size, HEAP_DEFAULT_GROW_SIZE);
	space = process_address_space(loaded.process);
	cr_assert_eq(address_space_copy_from(space, (uintptr_t)vaddr, bytes, sizeof(bytes)), ADDRESS_TRANSFER_OK);
	for (size_t i = 0u; i < 32u; i++) cr_assert_eq(bytes[i], (uint8_t)(0x40u + i));
	for (size_t i = 32u; i < sizeof(bytes); i++) cr_assert_eq(bytes[i], 0u, "BSS byte %zu was not zero", i);
	cr_assert_eq(address_space_validate_range(space, vaddr, 1u, ADDRESS_TRANSFER_EXEC | ADDRESS_TRANSFER_USER),
			ADDRESS_TRANSFER_OK);
	cr_assert_eq(address_space_validate_range(space, vaddr, 1u, ADDRESS_TRANSFER_WRITE | ADDRESS_TRANSFER_USER),
			ADDRESS_TRANSFER_ACCESS_DENIED);
	cr_assert_eq(
			address_space_validate_range(space, loaded.heap_base, 1u, ADDRESS_TRANSFER_WRITE | ADDRESS_TRANSFER_USER),
			ADDRESS_TRANSFER_OK);
	cr_assert_eq(
			address_space_validate_range(space, loaded.heap_base, 1u, ADDRESS_TRANSFER_EXEC | ADDRESS_TRANSFER_USER),
			ADDRESS_TRANSFER_ACCESS_DENIED);
	elf_test_destroy_loaded(&loaded);
}

Test(elf_loader_segments, keeps_text_and_data_permissions_independent) {
	struct elf_test_image image;
	struct boot_module module;
	struct kernel_elf_process loaded = {0};
	struct address_space* space;
	const uint64_t text_offset = TEST_MAPPING_GRANULE;
	const uint64_t data_offset = 2u * (uint64_t)TEST_MAPPING_GRANULE;
	const uint64_t text_vaddr = TEST_MAPPING_GRANULE + 4u * (uint64_t)TEST_MAPPING_GRANULE;
	const uint64_t data_vaddr = TEST_MAPPING_GRANULE + 8u * (uint64_t)TEST_MAPPING_GRANULE;
	uint8_t text[16], data[16];
	elf_test_init_environment();
	elf_test_image_init(&image, 2u);
	elf_test_header(&image)->entry = text_vaddr;
	elf_test_set_load(&image, 0u, text_offset, text_vaddr, sizeof(text), sizeof(text), ELF_TEST_PF_R | ELF_TEST_PF_X);
	elf_test_set_load(&image, 1u, data_offset, data_vaddr, sizeof(data), sizeof(data), ELF_TEST_PF_R | ELF_TEST_PF_W);
	memset(image.bytes + text_offset, 0x71, sizeof(text));
	memset(image.bytes + data_offset, 0x52, sizeof(data));
	module = elf_test_module(&image);
	cr_assert_eq(kernel_elf_load_process(&module, "two-segments", process_domain_root(), &loaded), KERNEL_ELF_LOAD_OK);
	space = process_address_space(loaded.process);
	cr_assert_eq(address_space_validate_range(space, text_vaddr, 1u, ADDRESS_TRANSFER_EXEC | ADDRESS_TRANSFER_USER),
			ADDRESS_TRANSFER_OK);
	cr_assert_eq(address_space_validate_range(space, text_vaddr, 1u, ADDRESS_TRANSFER_WRITE | ADDRESS_TRANSFER_USER),
			ADDRESS_TRANSFER_ACCESS_DENIED);
	cr_assert_eq(address_space_validate_range(space, data_vaddr, 1u, ADDRESS_TRANSFER_WRITE | ADDRESS_TRANSFER_USER),
			ADDRESS_TRANSFER_OK);
	cr_assert_eq(address_space_validate_range(space, data_vaddr, 1u, ADDRESS_TRANSFER_EXEC | ADDRESS_TRANSFER_USER),
			ADDRESS_TRANSFER_ACCESS_DENIED);
	cr_assert_eq(address_space_copy_from(space, text_vaddr, text, sizeof(text)), ADDRESS_TRANSFER_OK);
	cr_assert_eq(address_space_copy_from(space, data_vaddr, data, sizeof(data)), ADDRESS_TRANSFER_OK);
	for (size_t i = 0u; i < sizeof(text); i++) cr_assert_eq(text[i], 0x71u);
	for (size_t i = 0u; i < sizeof(data); i++) cr_assert_eq(data[i], 0x52u);
	elf_test_destroy_loaded(&loaded);
}

Test(elf_loader_segments, nonreadable_segment_omits_read_mapping_authority) {
	struct elf_test_image image;
	struct boot_module module;
	struct kernel_elf_process loaded = {0};
	const uint64_t file_offset = TEST_MAPPING_GRANULE;
	const uint64_t vaddr = TEST_MAPPING_GRANULE + 4u * (uint64_t)TEST_MAPPING_GRANULE;

	elf_test_init_environment();
	elf_test_image_init(&image, 1u);
	elf_test_header(&image)->entry = vaddr;
	elf_test_set_load(&image, 0u, file_offset, vaddr, 16u, 16u, ELF_TEST_PF_X);
	memset(image.bytes + file_offset, 0x31, 16u);
	module = elf_test_module(&image);
	cr_assert_eq(kernel_elf_load_process(&module, "execute-only", process_domain_root(), &loaded), KERNEL_ELF_LOAD_OK);
	cr_assert_eq(elf_test_published_mapping_count(), 2u);
	cr_assert_eq(elf_test_published_mapping_rights(0u), CAP_CALL | CAP_MAP | CAP_DESTROY | CAP_DELEGATE | CAP_EXEC);
	cr_assert_eq(elf_test_published_mapping_access(0u), MEMORY_ACCESS_EXEC);
	cr_assert_eq(
			address_space_validate_range(
					process_address_space(loaded.process), vaddr, 1u, ADDRESS_TRANSFER_READ | ADDRESS_TRANSFER_USER),
			ADDRESS_TRANSFER_ACCESS_DENIED);
	elf_test_destroy_loaded(&loaded);
}

Test(elf_loader_segments, segment_page_padding_does_not_expose_recycled_physical_contents) {
	struct elf_test_image image;
	struct boot_module module;
	struct kernel_elf_process loaded = {0};
	struct address_space* space;
	uint8_t first_byte = 0u, last_byte = 0u;
	const uint8_t poison = 0xd7u;
	const uint64_t page_offset = 0x120u;
	const uint64_t file_offset = TEST_MAPPING_GRANULE + page_offset;
	const uint64_t page_base = TEST_MAPPING_GRANULE + 8u * (uint64_t)TEST_MAPPING_GRANULE;
	const uint64_t vaddr = page_base + page_offset;
	elf_test_init_environment();
	elf_test_poison_recycled_memory(32u * TEST_MAPPING_GRANULE, poison);
	elf_test_image_init(&image, 1u);
	elf_test_header(&image)->entry = vaddr;
	elf_test_set_load(&image, 0u, file_offset, vaddr, 8u, 16u, ELF_TEST_PF_R | ELF_TEST_PF_X);
	memset(image.bytes + file_offset, 0x31, 8u);
	module = elf_test_module(&image);
	cr_assert_eq(kernel_elf_load_process(&module, "padding", process_domain_root(), &loaded), KERNEL_ELF_LOAD_OK);
	space = process_address_space(loaded.process);
	cr_assert_eq(address_space_copy_from(space, page_base, &first_byte, 1u), ADDRESS_TRANSFER_OK);
	cr_assert_eq(
			address_space_copy_from(space, page_base + TEST_MAPPING_GRANULE - 1u, &last_byte, 1u), ADDRESS_TRANSFER_OK);
	cr_assert_neq(first_byte, poison, "leading PT_LOAD page padding exposed recycled physical data");
	cr_assert_neq(last_byte, poison, "trailing PT_LOAD page padding exposed recycled physical data");
	elf_test_destroy_loaded(&loaded);
}

Test(elf_loader_segments, initial_heap_does_not_expose_recycled_physical_contents) {
	struct elf_test_image image;
	struct boot_module module;
	struct kernel_elf_process loaded = {0};
	struct address_space* space;
	uint8_t first_byte = 0u, last_byte = 0u;
	const uint8_t poison = 0xa6u;
	const uint64_t file_offset = TEST_MAPPING_GRANULE;
	const uint64_t vaddr = TEST_MAPPING_GRANULE + 4u * (uint64_t)TEST_MAPPING_GRANULE;
	uintptr_t heap_last;
	elf_test_init_environment();
	elf_test_poison_recycled_memory(32u * TEST_MAPPING_GRANULE, poison);
	elf_test_image_init(&image, 1u);
	elf_test_header(&image)->entry = vaddr;
	elf_test_set_load(&image, 0u, file_offset, vaddr, 16u, 16u, ELF_TEST_PF_R | ELF_TEST_PF_X);
	memset(image.bytes + file_offset, 0x19, 16u);
	module = elf_test_module(&image);
	cr_assert_eq(kernel_elf_load_process(&module, "heap-sanitize", process_domain_root(), &loaded), KERNEL_ELF_LOAD_OK);
	space = process_address_space(loaded.process);
	heap_last = loaded.heap_base + loaded.heap_size - 1u;
	cr_assert_eq(address_space_copy_from(space, loaded.heap_base, &first_byte, 1u), ADDRESS_TRANSFER_OK);
	cr_assert_eq(address_space_copy_from(space, heap_last, &last_byte, 1u), ADDRESS_TRANSFER_OK);
	cr_assert_neq(first_byte, poison, "initial heap exposed recycled physical data at its first byte");
	cr_assert_neq(last_byte, poison, "initial heap exposed recycled physical data at its last byte");
	elf_test_destroy_loaded(&loaded);
}
