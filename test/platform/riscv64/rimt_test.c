#include <stdint.h>
#include <string.h>

#include <firmware/acpi.h>

#include <criterion/criterion.h>

#include "../../../platforms/pc_riscv64/hal/iommu/rimt.h"

static void put16(uint8_t* data, size_t offset, uint16_t value) {
	memcpy(data + offset, &value, sizeof(value));
}

static void put32(uint8_t* data, size_t offset, uint32_t value) {
	memcpy(data + offset, &value, sizeof(value));
}

static void put64(uint8_t* data, size_t offset, uint64_t value) {
	memcpy(data + offset, &value, sizeof(value));
}

static struct acpi_sdt_header* rimt_table(uint8_t data[128]) {
	memset(data, 0, 128u);
	struct acpi_sdt_header* table = (struct acpi_sdt_header*)data;
	table->length = 128u;
	table->revision = 1u;
	put32(data, 36u, 2u);
	put32(data, 40u, 48u);
	data[48u] = 0u;
	data[49u] = 1u;
	put16(data, 50u, 40u);
	put64(data, 64u, 0x1000u);
	data[88u] = 1u;
	data[89u] = 1u;
	put16(data, 90u, 40u);
	put16(data, 102u, 2u);
	put16(data, 104u, 20u);
	put16(data, 106u, 1u);
	put32(data, 108u, 0x100u);
	put32(data, 112u, 16u);
	put32(data, 116u, 0x200u);
	put32(data, 120u, 48u);
	return table;
}

Test(riscv64_rimt, maps_pci_requester_to_destination_iommu) {
	uint8_t data[128];
	struct acpi_sdt_header* table = rimt_table(data);
	uint64_t address = 0u;
	uint32_t source = 0u;
	cr_assert_eq(riscv_rimt_pci_route(table, 2u, 0x105u, &address, &source), RISCV_RIMT_MATCH);
	cr_assert_eq(address, 0x1000u);
	cr_assert_eq(source, 0x205u);
	cr_assert_eq(riscv_rimt_pci_route(table, 3u, 0x105u, &address, &source), RISCV_RIMT_NO_ROUTE);
	cr_assert_eq(riscv_rimt_pci_route(table, 2u, 0x120u, &address, &source), RISCV_RIMT_NO_ROUTE);
}

Test(riscv64_rimt, rejects_mapping_to_invalid_destination_node) {
	uint8_t data[128];
	struct acpi_sdt_header* table = rimt_table(data);
	put32(data, 120u, 49u);
	uint64_t address = 0u;
	uint32_t source = 0u;
	cr_assert_eq(riscv_rimt_pci_route(table, 2u, 0x105u, &address, &source), RISCV_RIMT_FAILURE);
}
