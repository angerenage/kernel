#include <stdint.h>

#include <hal/iommu.h>

#include <criterion/criterion.h>

#include "../../../platforms/pc_x86_64/hal/iommu/routing.h"

static enum hal_iommu_pci_route_result route(const struct hal_iommu_controller_descriptor* descriptor, uint16_t segment,
		uint16_t requester_id, uint32_t* out_source) {
	*out_source = UINT32_C(0xdeadbeef);
	return x86_iommu_pci_route(descriptor, segment, requester_id, out_source);
}

Test(x86_64_iommu_routing, include_all_and_amd_units_own_their_segment) {
	struct hal_iommu_controller_descriptor descriptor = {
		.kind = HAL_IOMMU_KIND_INTEL_VTD,
		.firmware_flags = 1u,
		.firmware_segment = 3u,
	};
	uint32_t source;
	cr_assert_eq(route(&descriptor, 3u, 0x1234u, &source), HAL_IOMMU_PCI_MATCH);
	cr_assert_eq(source, 0x1234u);
	cr_assert_eq(route(&descriptor, 2u, 0x1234u, &source), HAL_IOMMU_PCI_NO_ROUTE);
	cr_assert_eq(source, UINT32_C(0xdeadbeef));

	descriptor.kind = HAL_IOMMU_KIND_AMD;
	descriptor.firmware_flags = 0u;
	cr_assert_eq(route(&descriptor, 3u, 0xffffu, &source), HAL_IOMMU_PCI_MATCH);
	cr_assert_eq(source, 0xffffu);
}

Test(x86_64_iommu_routing, scoped_unit_matches_one_hop_endpoints) {
	static const uint8_t scopes[] = {
		3u,
		8u,
		0u,
		0u,
		0u,
		0xffu,
		0u,
		0u,
		1u,
		8u,
		0u,
		0u,
		0u,
		0u,
		0x1fu,
		2u,
	};
	const struct hal_iommu_controller_descriptor descriptor = {
		.kind = HAL_IOMMU_KIND_INTEL_VTD,
		.firmware_scopes = scopes,
		.firmware_scopes_size = sizeof(scopes),
	};
	uint32_t source;
	cr_assert_eq(route(&descriptor, 0u, 0xfau, &source), HAL_IOMMU_PCI_MATCH);
	cr_assert_eq(source, 0xfau);
	cr_assert_eq(route(&descriptor, 0u, 0xfbu, &source), HAL_IOMMU_PCI_NO_ROUTE);
	cr_assert_eq(source, UINT32_C(0xdeadbeef));
}

Test(x86_64_iommu_routing, ambiguous_or_malformed_scopes_fail_closed) {
	static const uint8_t malformed[] = {1u, 8u, 0u, 0u, 0u, 0u, 1u};
	static const uint8_t multi_hop[] = {1u, 10u, 0u, 0u, 0u, 0u, 1u, 0u, 2u, 0u};
	static const uint8_t hierarchy[] = {2u, 8u, 0u, 0u, 0u, 0u, 1u, 0u};
	struct hal_iommu_controller_descriptor descriptor = {
		.kind = HAL_IOMMU_KIND_INTEL_VTD,
		.firmware_scopes = malformed,
		.firmware_scopes_size = sizeof(malformed),
	};
	uint32_t source;
	cr_assert_eq(route(&descriptor, 0u, 8u, &source), HAL_IOMMU_PCI_ROUTING_FAILURE);
	descriptor.firmware_scopes = multi_hop;
	descriptor.firmware_scopes_size = sizeof(multi_hop);
	cr_assert_eq(route(&descriptor, 0u, 8u, &source), HAL_IOMMU_PCI_ROUTING_FAILURE);
	descriptor.firmware_scopes = hierarchy;
	descriptor.firmware_scopes_size = sizeof(hierarchy);
	cr_assert_eq(route(&descriptor, 0u, 8u, &source), HAL_IOMMU_PCI_ROUTING_FAILURE);
}
