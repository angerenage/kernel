#include "../../kernel/src/capability/kernel_resource.h"

#include <base/boot_time.h>
#include <base/kernel_resource.h>

#include "../../kernel/src/capability/acpi.h"
#include "../../kernel/src/capability/boot_module.h"
#include "../../kernel/src/capability/boot_resource.h"
#include "../../kernel/src/capability/boot_time.h"
#include "../../kernel/src/capability/device_tree.h"
#include "../../kernel/src/capability/loader.h"
#include "../../kernel/src/capability/serial.h"
#if defined(IO_PORT_TEST)
#include "../../kernel/src/capability/io_port.h"
#endif
#include "test_support.h"

#if defined(IO_PORT_TEST)
#define IO_PORT_RESOURCE_EXTRA 1u
#else
#define IO_PORT_RESOURCE_EXTRA 0u
#endif

void dt_mock_set_available(bool available);

static cap_id_t init_resources(struct kernel_capability_test_context* ctx) {
	cr_assert(kernel_capability_boot_module_provider_init());
	cr_assert(kernel_capability_boot_resources_init());
	kernel_capability_serial_init();
	kernel_capability_loader_init();
#if defined(IO_PORT_TEST)
	cr_assert(kernel_capability_io_ports_init());
#endif
	kernel_capability_resources_init();
	return kernel_capability_resources_grant(process_pid(ctx->process));
}

Test(kernel_capability_resource, boot_time_is_listed_acquired_and_read) {
	struct kernel_capability_test_context ctx;
	const struct kernel_resources_list_request list_request = {
		.header = {.op = KERNEL_RESOURCES_OP_LIST}, .offset = 0u, .capacity = 1u
	};
	const struct kernel_resource_acquire_request acquire_request = {
		.header = {.op = KERNEL_RESOURCES_OP_ACQUIRE}, .id = KERNEL_RESOURCE_TYPE_BOOT_TIME
	};
	const struct boot_time_request time_request = {.op = BOOT_TIME_OP_GET};
	uint8_t list_storage[sizeof(struct kernel_resources_list_response) + sizeof(enum kernel_resource_type)];
	struct kernel_resources_list_response* list_response = (void*)list_storage;
	struct kernel_resource_acquire_response acquire_response;
	struct boot_time_response time_response;
	cap_id_t root_cap;
	syscall_result_t result;

	kernel_capability_test_begin(&ctx, "kernel-cap/resources-boot-time");
	boot_mock_set_boot_time(1796862271);
	cr_assert(kernel_capability_boot_time_init());
	cr_assert(kernel_capability_resources_init());
	root_cap = kernel_capability_resources_grant(process_pid(ctx.process));
	cr_assert_neq(root_cap, CAP_ID_INVALID);
	result = kernel_capability_test_call(
			root_cap, &list_request, sizeof(list_request), list_response, sizeof(list_storage));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(list_response->total, 1u);
	cr_assert_eq(list_response->returned, 1u);
	cr_assert_eq(list_response->ids[0], KERNEL_RESOURCE_TYPE_BOOT_TIME);
	result = kernel_capability_test_call(
			root_cap, &acquire_request, sizeof(acquire_request), &acquire_response, sizeof(acquire_response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	result = kernel_capability_test_call(
			acquire_response.cap, &time_request, sizeof(time_request), &time_response, sizeof(time_response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(time_response.unix_seconds, 1796862271);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_resource, boot_time_read_reports_unavailable_without_a_boot_date) {
	struct kernel_capability_test_context ctx;
	const struct kernel_resource_acquire_request acquire_request = {
		.header = {.op = KERNEL_RESOURCES_OP_ACQUIRE}, .id = KERNEL_RESOURCE_TYPE_BOOT_TIME
	};
	const struct boot_time_request time_request = {.op = BOOT_TIME_OP_GET};
	struct kernel_resource_acquire_response acquire_response;
	struct boot_time_response time_response;
	cap_id_t root_cap;
	syscall_result_t result;

	kernel_capability_test_begin(&ctx, "kernel-cap/resources-boot-time-unavailable");
	cr_assert(kernel_capability_boot_time_init());
	cr_assert(kernel_capability_resources_init());
	root_cap = kernel_capability_resources_grant(process_pid(ctx.process));
	cr_assert_neq(root_cap, CAP_ID_INVALID);
	result = kernel_capability_test_call(
			root_cap, &acquire_request, sizeof(acquire_request), &acquire_response, sizeof(acquire_response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	result = kernel_capability_test_call(
			acquire_response.cap, &time_request, sizeof(time_request), &time_response, sizeof(time_response));
	cr_assert_eq(result.status, SYSCALL_STATUS_UNAVAILABLE);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_resource, framebuffer_is_listed_only_when_available) {
	struct kernel_capability_test_context ctx;
	_Alignas(TEST_MAPPING_GRANULE) static uint8_t framebuffer_bytes[TEST_MAPPING_GRANULE];
	const struct boot_framebuffer framebuffer = {
		.address = framebuffer_bytes, .width = 4u, .height = 4u, .pitch = 16u, .bpp = 32u
	};
	const struct mem_range framebuffer_range = {
		.base = (uintptr_t)framebuffer_bytes,
		.length = sizeof(framebuffer_bytes),
		.type = MEM_RANGE_FRAMEBUFFER,
	};
	struct kernel_resources_list_request request = {
		.header = {.op = KERNEL_RESOURCES_OP_LIST}, .offset = 0u, .capacity = 5u
	};
	uint8_t response_storage[sizeof(struct kernel_resources_list_response) + 5u * sizeof(enum kernel_resource_type)];
	struct kernel_resources_list_response* response = (void*)response_storage;
	cap_id_t root_cap;
	syscall_result_t result;

	kernel_capability_test_begin(&ctx, "kernel-cap/resources-framebuffer");
	boot_mock_set_framebuffer(&framebuffer);
	boot_mock_set_memory_map(&framebuffer_range, 1u);
	root_cap = init_resources(&ctx);
	cr_assert_neq(root_cap, CAP_ID_INVALID);
	result = kernel_capability_test_call(root_cap, &request, sizeof(request), response, sizeof(response_storage));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(response->total, 3u + IO_PORT_RESOURCE_EXTRA);
	cr_assert_eq(response->returned, 3u + IO_PORT_RESOURCE_EXTRA);
	cr_assert_eq(response->ids[2], KERNEL_RESOURCE_TYPE_FRAMEBUFFER);
#if defined(IO_PORT_TEST)
	cr_assert_eq(response->ids[3], KERNEL_RESOURCE_TYPE_IO_PORTS);
#endif
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_resource, boot_inventory_is_hidden_until_provider_publication) {
	struct kernel_capability_test_context ctx;
	_Alignas(TEST_MAPPING_GRANULE) static uint8_t framebuffer_bytes[TEST_MAPPING_GRANULE];
	static const uint8_t module_bytes[] = {0x41u};
	const struct boot_module modules[] = {
		{.name = "one.bin", .address = (void*)module_bytes, .size = sizeof(module_bytes)},
	};
	const struct boot_framebuffer framebuffer = {
		.address = framebuffer_bytes, .width = 4u, .height = 4u, .pitch = 16u, .bpp = 32u
	};
	const struct mem_range framebuffer_range = {
		.base = (uintptr_t)framebuffer_bytes,
		.length = sizeof(framebuffer_bytes),
		.type = MEM_RANGE_FRAMEBUFFER,
	};
	const struct kernel_resources_list_request request = {
		.header = {.op = KERNEL_RESOURCES_OP_LIST}, .offset = 0u, .capacity = 2u
	};
	uint8_t response_storage[sizeof(struct kernel_resources_list_response) + 2u * sizeof(enum kernel_resource_type)];
	struct kernel_resources_list_response* response = (void*)response_storage;
	cap_id_t root_cap;

	kernel_capability_test_begin(&ctx, "kernel-cap/resources-publication");
	boot_mock_set_modules(modules, 1u);
	boot_mock_set_framebuffer(&framebuffer);
	boot_mock_set_memory_map(&framebuffer_range, 1u);
	cr_assert(kernel_capability_resources_init());
	root_cap = kernel_capability_resources_grant(process_pid(ctx.process));
	cr_assert_neq(root_cap, CAP_ID_INVALID);
	cr_assert_eq(
			kernel_capability_test_call(root_cap, &request, sizeof(request), response, sizeof(response_storage)).status,
			SYSCALL_STATUS_OK);
	cr_assert_eq(response->total, 0u);

	cr_assert(kernel_capability_boot_module_provider_init());
	cr_assert(kernel_capability_boot_resources_init());
	cr_assert_eq(
			kernel_capability_test_call(root_cap, &request, sizeof(request), response, sizeof(response_storage)).status,
			SYSCALL_STATUS_OK);
	cr_assert_eq(response->total, 2u);
	cr_assert_eq(response->ids[0], KERNEL_RESOURCE_TYPE_MODULES);
	cr_assert_eq(response->ids[1], KERNEL_RESOURCE_TYPE_FRAMEBUFFER);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_resource, serial_is_listed_only_with_an_initialized_console) {
	struct kernel_capability_test_context ctx;
	const struct kernel_resources_list_request request = {
		.header = {.op = KERNEL_RESOURCES_OP_LIST}, .offset = 0u, .capacity = 3u
	};
	uint8_t response_storage[sizeof(struct kernel_resources_list_response) + 3u * sizeof(enum kernel_resource_type)];
	struct kernel_resources_list_response* response = (void*)response_storage;
	cap_id_t root_cap;

	kernel_capability_test_begin(&ctx, "kernel-cap/resources-serial-availability");
	kernel_capability_test_serial_set_available(false);
	root_cap = init_resources(&ctx);
	cr_assert_neq(root_cap, CAP_ID_INVALID);
	cr_assert_eq(
			kernel_capability_test_call(root_cap, &request, sizeof(request), response, sizeof(response_storage)).status,
			SYSCALL_STATUS_OK);
	cr_assert_eq(response->total, 1u + IO_PORT_RESOURCE_EXTRA);
	cr_assert_eq(response->ids[0], KERNEL_RESOURCE_TYPE_LOADER);

	kernel_capability_test_serial_set_available(true);
	cr_assert_eq(
			kernel_capability_test_call(root_cap, &request, sizeof(request), response, sizeof(response_storage)).status,
			SYSCALL_STATUS_OK);
	cr_assert_eq(response->total, 2u + IO_PORT_RESOURCE_EXTRA);
	cr_assert_eq(response->ids[0], KERNEL_RESOURCE_TYPE_SERIAL);
	cr_assert_eq(response->ids[1], KERNEL_RESOURCE_TYPE_LOADER);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_resource, empty_and_zero_capacity_lists_report_totals) {
	struct kernel_capability_test_context ctx;
	const struct boot_module modules[] = {{.name = "one.bin", .size = 1u}};
	struct kernel_resources_list_request request = {
		.header = {.op = KERNEL_RESOURCES_OP_LIST}, .offset = 0u, .capacity = 0u
	};
	struct kernel_resources_list_response response;
	cap_id_t root_cap;
	syscall_result_t result;

	kernel_capability_test_begin(&ctx, "kernel-cap/resources-list");
	root_cap = init_resources(&ctx);
	cr_assert_neq(root_cap, CAP_ID_INVALID);
	result = kernel_capability_test_call(root_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(response.total, 2u + IO_PORT_RESOURCE_EXTRA);
	cr_assert_eq(response.returned, 0u);

	boot_mock_set_modules(modules, 1u);
	cr_assert(kernel_capability_boot_module_provider_init());
	result = kernel_capability_test_call(root_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(response.total, 3u + IO_PORT_RESOURCE_EXTRA);
	cr_assert_eq(response.returned, 0u);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_resource, serial_and_loader_are_acquired_from_the_registry) {
	struct kernel_capability_test_context ctx;
	struct kernel_resource_acquire_request request = {.header = {.op = KERNEL_RESOURCES_OP_ACQUIRE}};
	struct kernel_resource_acquire_response response;
	struct capability* acquired;
	cap_id_t root_cap;
	syscall_result_t result;

	kernel_capability_test_begin(&ctx, "kernel-cap/resources-core-providers");
	root_cap = init_resources(&ctx);
	cr_assert_neq(root_cap, CAP_ID_INVALID);
	request.id = KERNEL_RESOURCE_TYPE_SERIAL;
	result = kernel_capability_test_call(root_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	acquired = cap_acquire(response.cap);
	cr_assert_not_null(acquired);
	cr_assert_eq(cap_rights(acquired), CAP_CALL | CAP_WRITE | CAP_DELEGATE | CAP_DELEGATE_PEER);
	cap_release(acquired);

	request.id = KERNEL_RESOURCE_TYPE_LOADER;
	result = kernel_capability_test_call(root_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	acquired = cap_acquire(response.cap);
	cr_assert_not_null(acquired);
	cr_assert_eq(cap_rights(acquired), CAP_CALL | CAP_DELEGATE);
	cap_release(acquired);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_resource, acpi_is_listed_and_acquired_only_when_firmware_is_available) {
	struct kernel_capability_test_context ctx;
	struct kernel_resources_list_request list_request = {
		.header = {.op = KERNEL_RESOURCES_OP_LIST}, .offset = 0u, .capacity = 5u
	};
	uint8_t list_storage[sizeof(struct kernel_resources_list_response) + 5u * sizeof(enum kernel_resource_type)];
	struct kernel_resources_list_response* list_response = (void*)list_storage;
	const struct kernel_resource_acquire_request acquire_request = {
		.header = {.op = KERNEL_RESOURCES_OP_ACQUIRE}, .id = KERNEL_RESOURCE_TYPE_ACPI
	};
	struct kernel_resource_acquire_response acquire_response;
	struct capability* acquired;

	kernel_capability_test_begin(&ctx, "kernel-cap/resources-acpi");
	acpi_mock_set_available(true);
	cr_assert(kernel_capability_acpi_init());
	cap_id_t root_cap = init_resources(&ctx);
	cr_assert_neq(root_cap, CAP_ID_INVALID);
	syscall_result_t result = kernel_capability_test_call(
			root_cap, &list_request, sizeof(list_request), list_response, sizeof(list_storage));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(list_response->total, 3u + IO_PORT_RESOURCE_EXTRA);
	cr_assert_eq(list_response->returned, 3u + IO_PORT_RESOURCE_EXTRA);
	cr_assert_eq(list_response->ids[2], KERNEL_RESOURCE_TYPE_ACPI);

	result = kernel_capability_test_call(
			root_cap, &acquire_request, sizeof(acquire_request), &acquire_response, sizeof(acquire_response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	acquired = cap_acquire(acquire_response.cap);
	cr_assert_not_null(acquired);
	cr_assert_eq(cap_rights(acquired), CAP_CALL | CAP_READ | CAP_MANAGE | CAP_DELEGATE);
	cap_release(acquired);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_resource, device_tree_is_listed_and_acquired_only_when_firmware_is_available) {
	struct kernel_capability_test_context ctx;
	struct kernel_resources_list_request list_request = {
		.header = {.op = KERNEL_RESOURCES_OP_LIST}, .offset = 0u, .capacity = 5u
	};
	uint8_t list_storage[sizeof(struct kernel_resources_list_response) + 5u * sizeof(enum kernel_resource_type)];
	struct kernel_resources_list_response* list_response = (void*)list_storage;
	const struct kernel_resource_acquire_request acquire_request = {
		.header = {.op = KERNEL_RESOURCES_OP_ACQUIRE}, .id = KERNEL_RESOURCE_TYPE_DEVICE_TREE
	};
	struct kernel_resource_acquire_response acquire_response;
	struct capability* acquired;

	kernel_capability_test_begin(&ctx, "kernel-cap/resources-device-tree");
	cap_id_t root_cap = init_resources(&ctx);
	cr_assert_neq(root_cap, CAP_ID_INVALID);
	syscall_result_t result = kernel_capability_test_call(
			root_cap, &list_request, sizeof(list_request), list_response, sizeof(list_storage));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(list_response->total, 2u + IO_PORT_RESOURCE_EXTRA);
	result = kernel_capability_test_call(
			root_cap, &acquire_request, sizeof(acquire_request), &acquire_response, sizeof(acquire_response));
	cr_assert_eq(result.status, SYSCALL_STATUS_UNAVAILABLE);

	dt_mock_set_available(true);
	cr_assert(kernel_capability_device_tree_init());
	result = kernel_capability_test_call(
			root_cap, &list_request, sizeof(list_request), list_response, sizeof(list_storage));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(list_response->total, 3u + IO_PORT_RESOURCE_EXTRA);
	cr_assert_eq(list_response->returned, 3u + IO_PORT_RESOURCE_EXTRA);
	cr_assert_eq(list_response->ids[2], KERNEL_RESOURCE_TYPE_DEVICE_TREE);

	result = kernel_capability_test_call(
			root_cap, &acquire_request, sizeof(acquire_request), &acquire_response, sizeof(acquire_response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	acquired = cap_acquire(acquire_response.cap);
	cr_assert_not_null(acquired);
	cr_assert_eq(cap_rights(acquired), CAP_CALL | CAP_READ | CAP_DELEGATE);
	cap_release(acquired);
	kernel_capability_test_end(&ctx);
}

#if defined(IO_PORT_TEST)
Test(kernel_capability_resource, io_ports_are_acquired_only_on_x86_64) {
	struct kernel_capability_test_context ctx;
	const struct kernel_resource_acquire_request request = {
		.header = {.op = KERNEL_RESOURCES_OP_ACQUIRE}, .id = KERNEL_RESOURCE_TYPE_IO_PORTS
	};
	struct kernel_resource_acquire_response response;
	struct capability* acquired;

	kernel_capability_test_begin(&ctx, "kernel-cap/resources-io-ports");
	cap_id_t root_cap = init_resources(&ctx);
	cr_assert_neq(root_cap, CAP_ID_INVALID);
	syscall_result_t result =
			kernel_capability_test_call(root_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	acquired = cap_acquire(response.cap);
	cr_assert_not_null(acquired);
	cr_assert_eq(cap_rights(acquired), CAP_CALL | CAP_READ | CAP_WRITE | CAP_MAP | CAP_DERIVE | CAP_DELEGATE);
	cap_release(acquired);
	kernel_capability_test_end(&ctx);
}
#endif

Test(kernel_capability_resource, listing_is_paginated_and_acquisition_targets_the_caller) {
	struct kernel_capability_test_context ctx;
	const struct boot_module modules[] = {{.name = "one.bin", .size = 1u}};
	struct kernel_resources_list_request list_request = {
		.header = {.op = KERNEL_RESOURCES_OP_LIST}, .offset = 0u, .capacity = 1u
	};
	uint8_t list_storage[sizeof(struct kernel_resources_list_response) + sizeof(enum kernel_resource_type)];
	struct kernel_resources_list_response* list_response = (void*)list_storage;
	const struct kernel_resource_acquire_request acquire_request = {
		.header = {.op = KERNEL_RESOURCES_OP_ACQUIRE}, .id = KERNEL_RESOURCE_TYPE_MODULES
	};
	struct kernel_resource_acquire_response acquire_response;
	struct capability* acquired;
	cap_id_t root_cap;
	syscall_result_t result;

	kernel_capability_test_begin(&ctx, "kernel-cap/resources-acquire");
	boot_mock_set_modules(modules, 1u);
	root_cap = init_resources(&ctx);
	cr_assert_neq(root_cap, CAP_ID_INVALID);
	result = kernel_capability_test_call(
			root_cap, &list_request, sizeof(list_request), list_response, sizeof(list_storage));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(list_response->total, 3u + IO_PORT_RESOURCE_EXTRA);
	cr_assert_eq(list_response->returned, 1u);
	cr_assert_eq(list_response->ids[0], KERNEL_RESOURCE_TYPE_MODULES);
	list_request.offset = 3u + IO_PORT_RESOURCE_EXTRA;
	result = kernel_capability_test_call(
			root_cap, &list_request, sizeof(list_request), list_response, sizeof(list_storage));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(list_response->total, 3u + IO_PORT_RESOURCE_EXTRA);
	cr_assert_eq(list_response->returned, 0u);

	result = kernel_capability_test_call(
			root_cap, &acquire_request, sizeof(acquire_request), &acquire_response, sizeof(acquire_response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	acquired = cap_acquire(acquire_response.cap);
	cr_assert_not_null(acquired);
	cr_assert_eq(acquired->target, process_pid(ctx.process));
	cr_assert_eq(cap_rights(acquired), CAP_CALL | CAP_READ | CAP_DELEGATE);
	cap_release(acquired);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_resource, unavailable_unknown_and_insufficient_rights_are_rejected_without_grants) {
	struct kernel_capability_test_context ctx;
	const struct boot_module modules[] = {{.name = "one.bin", .size = 1u}};
	struct kernel_resource_acquire_request request = {
		.header = {.op = KERNEL_RESOURCES_OP_ACQUIRE}, .id = KERNEL_RESOURCE_TYPE_MODULES
	};
	struct kernel_resource_acquire_response response;
	struct capability* root;
	cap_id_t root_cap;
	cap_id_t call_only_cap;
	size_t grants_before;
	syscall_result_t result;

	kernel_capability_test_begin(&ctx, "kernel-cap/resources-errors");
	root_cap = init_resources(&ctx);
	cr_assert_neq(root_cap, CAP_ID_INVALID);
	grants_before = capability_count();
	result = kernel_capability_test_call(root_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_UNAVAILABLE);
	cr_assert_eq(capability_count(), grants_before);

	request.id = 99u;
	result = kernel_capability_test_call(root_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_eq(capability_count(), grants_before);

	boot_mock_set_modules(modules, 1u);
	request.id = KERNEL_RESOURCE_TYPE_MODULES;
	result = kernel_capability_test_call(root_cap, &request, sizeof(request), &response, sizeof(response) - 1u);
	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_eq(capability_count(), grants_before);

	root = cap_acquire(root_cap);
	cr_assert_not_null(root);
	call_only_cap = cap_create(root->cap_object_id, process_pid(ctx.process), CAP_CALL, root);
	cap_release(root);
	cr_assert_neq(call_only_cap, CAP_ID_INVALID);
	request.id = KERNEL_RESOURCE_TYPE_MODULES;
	result = kernel_capability_test_call(call_only_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_DENIED);
	kernel_capability_test_end(&ctx);
}
