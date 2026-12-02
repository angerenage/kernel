#include "routing.h"

#include <stddef.h>

#define VTD_DRHD_INCLUDE_ALL 1u
#define VTD_SCOPE_ENDPOINT 1u
#define VTD_SCOPE_SUBHIERARCHY 2u
#define VTD_SCOPE_IOAPIC 3u
#define VTD_SCOPE_HPET 4u
#define VTD_SCOPE_NAMESPACE 5u
#define VTD_SCOPE_HEADER_SIZE 6u
#define VTD_SCOPE_ONE_HOP_SIZE 8u

static enum hal_iommu_pci_route_result vtd_scoped_route(
		const struct hal_iommu_controller_descriptor* descriptor, uint16_t requester_id) {
	const uint8_t* cursor = descriptor->firmware_scopes;
	size_t remaining = descriptor->firmware_scopes_size;
	if (remaining != 0u && cursor == NULL) return HAL_IOMMU_PCI_ROUTING_FAILURE;

	while (remaining != 0u) {
		if (remaining < VTD_SCOPE_HEADER_SIZE) return HAL_IOMMU_PCI_ROUTING_FAILURE;
		uint8_t type = cursor[0];
		uint8_t length = cursor[1];
		if (length < VTD_SCOPE_HEADER_SIZE || length > remaining || ((length - VTD_SCOPE_HEADER_SIZE) & 1u) != 0u)
			return HAL_IOMMU_PCI_ROUTING_FAILURE;
		if (type == VTD_SCOPE_ENDPOINT) {
			if (length != VTD_SCOPE_ONE_HOP_SIZE || cursor[6] > 31u || cursor[7] > 7u)
				return HAL_IOMMU_PCI_ROUTING_FAILURE;
			uint16_t scoped_requester =
					(uint16_t)((uint16_t)cursor[5] << 8u) | (uint16_t)((uint16_t)cursor[6] << 3u) | cursor[7];
			if (scoped_requester == requester_id) return HAL_IOMMU_PCI_MATCH;
		}
		else if (type == VTD_SCOPE_SUBHIERARCHY) {
			/* Resolving a downstream hierarchy requires PCI bridge topology that is not available here. */
			return HAL_IOMMU_PCI_ROUTING_FAILURE;
		}
		else if (type != VTD_SCOPE_IOAPIC && type != VTD_SCOPE_HPET && type != VTD_SCOPE_NAMESPACE)
			return HAL_IOMMU_PCI_ROUTING_FAILURE;
		cursor += length;
		remaining -= length;
	}
	return HAL_IOMMU_PCI_NO_ROUTE;
}

enum hal_iommu_pci_route_result x86_iommu_pci_route(const struct hal_iommu_controller_descriptor* descriptor,
		uint16_t segment, uint16_t requester_id, uint32_t* out_source_id) {
	if (descriptor == NULL || out_source_id == NULL) return HAL_IOMMU_PCI_ROUTING_FAILURE;
	if (descriptor->firmware_segment != segment) return HAL_IOMMU_PCI_NO_ROUTE;

	enum hal_iommu_pci_route_result result;
	if (descriptor->kind == HAL_IOMMU_KIND_INTEL_VTD) {
		result = (descriptor->firmware_flags & VTD_DRHD_INCLUDE_ALL) != 0u ? HAL_IOMMU_PCI_MATCH
		                                                                   : vtd_scoped_route(descriptor, requester_id);
	}
	else if (descriptor->kind == HAL_IOMMU_KIND_AMD) result = HAL_IOMMU_PCI_MATCH;
	else return HAL_IOMMU_PCI_ROUTING_FAILURE;

	if (result == HAL_IOMMU_PCI_MATCH) *out_source_id = requester_id;
	return result;
}
