#include "rimt.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <firmware/acpi.h>

static bool read_nodes(const struct acpi_sdt_header* table, uint32_t* out_count, uint32_t* out_offset) {
	if (table == NULL || out_count == NULL || out_offset == NULL || table->revision != 1u || table->length < 48u)
		return false;
	memcpy(out_count, (const uint8_t*)table + 36u, sizeof(*out_count));
	memcpy(out_offset, (const uint8_t*)table + 40u, sizeof(*out_offset));
	return *out_offset >= 48u && *out_offset <= table->length;
}

static const uint8_t* iommu_at_offset(
		const struct acpi_sdt_header* table, uint32_t node_count, uint32_t node_offset, uint32_t target) {
	const uint8_t* base = (const uint8_t*)table;
	const uint8_t* cursor = base + node_offset;
	const uint8_t* end = base + table->length;
	for (uint32_t index = 0u; index < node_count; index++) {
		if ((size_t)(end - cursor) < 4u) return NULL;
		uint16_t length;
		memcpy(&length, cursor + 2u, sizeof(length));
		if (length < 8u || (size_t)(end - cursor) < length) return NULL;
		if ((uint32_t)(cursor - base) == target)
			return cursor[0] == 0u && cursor[1] == 1u && length >= 40u ? cursor : NULL;
		cursor += length;
	}
	return NULL;
}

enum riscv_rimt_route_result riscv_rimt_pci_route(const struct acpi_sdt_header* table, uint16_t segment,
		uint16_t requester_id, uint64_t* out_controller_address, uint32_t* out_source_id) {
	uint32_t node_count;
	uint32_t node_offset;
	uint64_t matched_address = 0u;
	uint32_t matched_source = 0u;
	bool matched = false;
	if (out_controller_address == NULL || out_source_id == NULL || !read_nodes(table, &node_count, &node_offset))
		return RISCV_RIMT_FAILURE;

	const uint8_t* base = (const uint8_t*)table;
	const uint8_t* cursor = base + node_offset;
	const uint8_t* end = base + table->length;
	for (uint32_t index = 0u; index < node_count; index++) {
		if ((size_t)(end - cursor) < 4u) return RISCV_RIMT_FAILURE;
		uint16_t length;
		memcpy(&length, cursor + 2u, sizeof(length));
		if (length < 8u || (size_t)(end - cursor) < length) return RISCV_RIMT_FAILURE;
		if (cursor[0] == 1u && cursor[1] == 1u) {
			uint16_t node_segment;
			uint16_t mapping_offset;
			uint16_t mapping_count;
			if (length < 20u) return RISCV_RIMT_FAILURE;
			memcpy(&node_segment, cursor + 14u, sizeof(node_segment));
			memcpy(&mapping_offset, cursor + 16u, sizeof(mapping_offset));
			memcpy(&mapping_count, cursor + 18u, sizeof(mapping_count));
			if (mapping_offset < 20u || mapping_offset > length || mapping_count > (length - mapping_offset) / 20u)
				return RISCV_RIMT_FAILURE;
			if (node_segment == segment) {
				for (uint16_t mapping = 0u; mapping < mapping_count; mapping++) {
					const uint8_t* entry = cursor + mapping_offset + (size_t)mapping * 20u;
					uint32_t source_base;
					uint32_t source_count;
					uint32_t destination_base;
					uint32_t destination_offset;
					memcpy(&source_base, entry, sizeof(source_base));
					memcpy(&source_count, entry + 4u, sizeof(source_count));
					memcpy(&destination_base, entry + 8u, sizeof(destination_base));
					memcpy(&destination_offset, entry + 12u, sizeof(destination_offset));
					if (source_count == 0u || (uint64_t)source_base + source_count > (uint64_t)UINT32_MAX + 1u)
						return RISCV_RIMT_FAILURE;
					if (requester_id < source_base || requester_id - source_base >= source_count) continue;
					if (destination_base > UINT32_MAX - (requester_id - source_base)) return RISCV_RIMT_FAILURE;
					const uint8_t* iommu = iommu_at_offset(table, node_count, node_offset, destination_offset);
					if (iommu == NULL) return RISCV_RIMT_FAILURE;
					uint32_t flags;
					uint64_t address;
					memcpy(&address, iommu + 16u, sizeof(address));
					memcpy(&flags, iommu + 24u, sizeof(flags));
					if ((flags & 1u) != 0u || address == 0u) return RISCV_RIMT_FAILURE;
					uint32_t source = destination_base + (requester_id - source_base);
					if (matched && (matched_address != address || matched_source != source)) return RISCV_RIMT_FAILURE;
					matched = true;
					matched_address = address;
					matched_source = source;
				}
			}
		}
		cursor += length;
	}
	if (!matched) return RISCV_RIMT_NO_ROUTE;
	*out_controller_address = matched_address;
	*out_source_id = matched_source;
	return RISCV_RIMT_MATCH;
}
