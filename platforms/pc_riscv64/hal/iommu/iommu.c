#include "iommu.h"

#include <string.h>

#include <firmware/acpi.h>
#include <firmware/dt/device.h>
#include <hal/device_tree.h>
#include <hal/iommu.h>

#include "rimt.h"
#include "riscv.h"

static size_t dt_controllers(size_t target, uintptr_t* out_address) {
	size_t count = 0u;
	size_t device_count = dt_device_count("riscv,iommu");

	for (size_t index = 0u; index < device_count; index++) {
		struct dt_reg reg;

		if (!dt_node_reg(dt_device_at("riscv,iommu", index), 0u, &reg) || reg.address == 0u ||
				reg.address > UINTPTR_MAX)
			continue;
		if (count == target && out_address != NULL) *out_address = (uintptr_t)reg.address;
		count++;
	}
	return count;
}

size_t riscv64_iommu_acpi_consumed_tables(struct hal_acpi_consumed_table* tables, size_t capacity) {
	if (tables != NULL && capacity != 0u) tables[0] = (struct hal_acpi_consumed_table){.signature = "RIMT"};
	return 1u;
}

size_t riscv64_iommu_device_tree_consumed_nodes(struct hal_device_tree_consumed_node* nodes, size_t capacity) {
	size_t count = 0u;
	size_t device_count = dt_device_count("riscv,iommu");

	for (size_t index = 0u; index < device_count; index++) {
		struct dt_node node = dt_device_at("riscv,iommu", index);
		struct dt_reg reg;

		if (!dt_node_reg(node, 0u, &reg) || reg.address == 0u || reg.address > UINTPTR_MAX) continue;
		if (nodes != NULL && count < capacity) {
			nodes[count] = (struct hal_device_tree_consumed_node){
				.node = node,
				.kind = HAL_DEVICE_TREE_REFERENCE_DMA_CONTROLLER,
				.value = reg.address,
				.specifier_cells = 1u,
			};
		}
		count++;
	}
	return count;
}

static size_t acpi_controllers(size_t target, uintptr_t* out_address) {
	const struct acpi_sdt_header* table = acpi_table_next("RIMT", NULL);
	if (table == NULL || table->length < 48u) return 0u;
	uint32_t node_count;
	uint32_t node_offset;
	memcpy(&node_count, (const uint8_t*)table + 36u, sizeof(node_count));
	memcpy(&node_offset, (const uint8_t*)table + 40u, sizeof(node_offset));
	if (node_offset < 48u || node_offset > table->length) return 0u;
	const uint8_t* cursor = (const uint8_t*)table + node_offset;
	const uint8_t* end = (const uint8_t*)table + table->length;
	size_t count = 0u;
	for (uint32_t node = 0u; node < node_count; node++) {
		if ((size_t)(end - cursor) < 4u) return count;
		uint16_t length;
		memcpy(&length, cursor + 2u, sizeof(length));
		if (length < 8u || (size_t)(end - cursor) < length) return count;
		if (cursor[0] == 0u && length >= 40u) {
			uint64_t address;
			uint32_t flags;
			memcpy(&address, cursor + 16u, sizeof(address));
			memcpy(&flags, cursor + 24u, sizeof(flags));
			if ((flags & 1u) == 0u && address != 0u && address <= UINTPTR_MAX) {
				if (out_address != NULL && count == target) *out_address = (uintptr_t)address;
				count++;
			}
		}
		cursor += length;
	}
	return count;
}

size_t hal_iommu_controller_count(void) {
	return dt_controllers(SIZE_MAX, NULL) + acpi_controllers(SIZE_MAX, NULL);
}

bool hal_iommu_controller_at(size_t index, struct hal_iommu_controller_descriptor* out_descriptor) {
	uintptr_t address;
	if (out_descriptor == NULL) return false;
	size_t count = dt_controllers(index, &address);
	if (index >= count && index - count >= acpi_controllers(index - count, &address)) return false;
	*out_descriptor =
			(struct hal_iommu_controller_descriptor){.kind = HAL_IOMMU_KIND_RISCV, .register_address = address};
	return true;
}

enum hal_iommu_pci_route_result hal_iommu_pci_source(const struct hal_iommu_controller_descriptor* descriptor,
		uint16_t segment, uint16_t requester_id, uint32_t* out_source_id) {
	uint64_t dt_controller_address;
	uint64_t acpi_controller_address;
	uint32_t dt_source_id;
	uint32_t acpi_source_id;

	if (descriptor == NULL || out_source_id == NULL) return HAL_IOMMU_PCI_ROUTING_FAILURE;
	bool dt_routed = dt_pci_iommu_route(segment, requester_id, &dt_controller_address, &dt_source_id);
	const struct acpi_sdt_header* table = acpi_table_next("RIMT", NULL);
	enum riscv_rimt_route_result acpi_result =
			table == NULL
	                ? RISCV_RIMT_NO_ROUTE
	                : riscv_rimt_pci_route(table, segment, requester_id, &acpi_controller_address, &acpi_source_id);
	if (acpi_result == RISCV_RIMT_FAILURE) return HAL_IOMMU_PCI_ROUTING_FAILURE;
	if (dt_routed && acpi_result == RISCV_RIMT_MATCH &&
			(dt_controller_address != acpi_controller_address || dt_source_id != acpi_source_id))
		return HAL_IOMMU_PCI_ROUTING_FAILURE;
	uint64_t controller_address = dt_routed ? dt_controller_address : acpi_controller_address;
	uint32_t source_id = dt_routed ? dt_source_id : acpi_source_id;
	if (!dt_routed && acpi_result != RISCV_RIMT_MATCH) return HAL_IOMMU_PCI_NO_ROUTE;
	if (controller_address != descriptor->register_address) return HAL_IOMMU_PCI_OTHER_CONTROLLER;
	*out_source_id = source_id;
	return HAL_IOMMU_PCI_MATCH;
}

bool hal_iommu_controller_init(struct hal_iommu_controller_state* controller,
		const struct hal_iommu_controller_descriptor* descriptor, struct hal_iommu_info* out_info) {
	return descriptor != NULL && descriptor->kind == HAL_IOMMU_KIND_RISCV &&
	       riscv_iommu_controller_init(controller, descriptor, out_info);
}
void hal_iommu_controller_deinit(struct hal_iommu_controller_state* controller) {
	riscv_iommu_controller_deinit(controller);
}
enum hal_iommu_fault_poll_result hal_iommu_fault_poll(
		struct hal_iommu_controller_state* controller, struct hal_iommu_fault_record* out_fault) {
	return riscv_iommu_fault_poll(controller, out_fault);
}
bool hal_iommu_mapping_supported(const struct hal_iommu_controller_state* controller, uint64_t access) {
	return riscv_iommu_mapping_supported(controller, access);
}
bool hal_iommu_space_init(
		struct hal_iommu_controller_state* controller, uint32_t context_id, struct hal_iommu_space_state* space) {
	return riscv_iommu_space_init(controller, context_id, space);
}
void hal_iommu_space_deinit(struct hal_iommu_controller_state* controller, struct hal_iommu_space_state* space) {
	riscv_iommu_space_deinit(controller, space);
}
bool hal_iommu_map(struct hal_iommu_controller_state* controller, struct hal_iommu_space_state* space,
		const struct hal_iommu_map_request* request) {
	return riscv_iommu_map(controller, space, request);
}
bool hal_iommu_unmap(struct hal_iommu_controller_state* controller, struct hal_iommu_space_state* space,
		uint64_t io_address, size_t size) {
	return riscv_iommu_unmap(controller, space, io_address, size);
}

bool hal_iommu_protect(struct hal_iommu_controller_state* controller, struct hal_iommu_space_state* space,
		uint64_t io_address, size_t size, uint64_t access) {
	return riscv_iommu_protect(controller, space, io_address, size, access);
}

bool hal_iommu_attach(struct hal_iommu_controller_state* controller, struct hal_iommu_space_state* space,
		uint32_t source_id, struct hal_iommu_attachment_state* attachment) {
	return riscv_iommu_attach(controller, space, source_id, attachment);
}
bool hal_iommu_detach(struct hal_iommu_controller_state* controller, uint32_t source_id,
		struct hal_iommu_attachment_state* attachment) {
	return riscv_iommu_detach(controller, source_id, attachment);
}
