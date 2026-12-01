#pragma once

#include <stdbool.h>
#include <stdint.h>

#define AMD_IOMMU_EFR_HATS_SHIFT 10u
#define AMD_IOMMU_EFR_HATS_MASK 3u

static inline bool x86_amd_iommu_host_levels(uint64_t extended_features, uint8_t* out_levels) {
	if (out_levels == NULL) return false;
	uint8_t hats = (uint8_t)((extended_features >> AMD_IOMMU_EFR_HATS_SHIFT) & AMD_IOMMU_EFR_HATS_MASK);
	if (hats == AMD_IOMMU_EFR_HATS_MASK) return false;
	*out_levels = (uint8_t)(4u + hats);
	return true;
}
