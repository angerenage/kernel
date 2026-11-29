#pragma once

#include <hal/hcf.h>
#include <core/pmm.h>

static inline void paging_release_extent(struct pmm_extent extent) {
	if (extent.size != 0u && !pmm_free(extent)) hcf();
}
