#pragma once

#include <stdint.h>

#include <hal/iommu.h>

enum hal_iommu_pci_route_result x86_iommu_pci_route(const struct hal_iommu_controller_descriptor* descriptor,
		uint16_t segment, uint16_t requester_id, uint32_t* out_source_id);
