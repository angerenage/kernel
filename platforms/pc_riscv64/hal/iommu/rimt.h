#pragma once

#include <stdint.h>

struct acpi_sdt_header;

enum riscv_rimt_route_result {
	RISCV_RIMT_NO_ROUTE = 0,
	RISCV_RIMT_MATCH,
	RISCV_RIMT_FAILURE,
};

enum riscv_rimt_route_result riscv_rimt_pci_route(const struct acpi_sdt_header* table, uint16_t segment,
		uint16_t requester_id, uint64_t* out_controller_address, uint32_t* out_source_id);
