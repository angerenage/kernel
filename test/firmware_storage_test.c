#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <boot/info.h>
#include <firmware/init.h>
#include <core/memory_backing.h>

#include <criterion/criterion.h>

#include "../firmware/storage.h"
#include "memory_backing/test_support.h"

static struct firmware_storage_span test_acpi_spans[2];
static size_t test_acpi_span_count;
static struct firmware_storage_span test_dt_spans[2];
static size_t test_dt_span_count;

bool acpi_init(const struct boot_info* info) {
	(void)info;
	return true;
}

bool dt_init(const struct boot_info* info) {
	(void)info;
	return true;
}

static bool test_spans_copy(const struct firmware_storage_span* source, size_t count,
		struct firmware_storage_span* spans, size_t capacity, size_t* out_count) {
	if (out_count == NULL) return false;
	*out_count = count;
	if (spans == NULL) return true;
	if (capacity < count) return false;
	for (size_t index = 0u; index < count; index++) spans[index] = source[index];
	return true;
}

bool acpi_storage_spans(struct firmware_storage_span* spans, size_t capacity, size_t* out_count) {
	return test_spans_copy(test_acpi_spans, test_acpi_span_count, spans, capacity, out_count);
}

bool dt_storage_spans(struct firmware_storage_span* spans, size_t capacity, size_t* out_count) {
	return test_spans_copy(test_dt_spans, test_dt_span_count, spans, capacity, out_count);
}

static bool test_claim(uintptr_t address, size_t size, struct memory_backing** out) {
	return memory_backing_create_physical(
			&(const struct memory_backing_physical_request){
				.physical_address = address,
				.size = size,
				.external_cpu_accessible = true,
			},
			out);
}

Test(firmware_storage, claims_and_merges_validated_physical_spans) {
	struct memory_backing* overlap = NULL;

	backing_test_pmm_init();
	size_t granule = backing_test_granule();
	uintptr_t base = UINT32_C(0x40000000);
	test_acpi_spans[0] = (struct firmware_storage_span){.physical_address = base + 8u, .size = granule};
	test_acpi_span_count = 1u;
	test_dt_spans[0] = (struct firmware_storage_span){.physical_address = base + granule, .size = granule};
	test_dt_span_count = 1u;
	cr_assert(firmware_retain());
	cr_assert(firmware_retain());
	cr_assert_not(test_claim(base, 3u * granule, &overlap));
	cr_assert_null(overlap);
}

Test(firmware_storage, failed_claim_rolls_back_earlier_spans_for_retry) {
	struct memory_backing* conflict = NULL;
	struct memory_backing* released = NULL;

	backing_test_pmm_init();
	size_t granule = backing_test_granule();
	uintptr_t first = UINT32_C(0x50000000);
	uintptr_t second = UINT32_C(0x60000000);
	test_acpi_spans[0] = (struct firmware_storage_span){.physical_address = first + 8u, .size = 16u};
	test_acpi_span_count = 1u;
	test_dt_spans[0] = (struct firmware_storage_span){.physical_address = second + 8u, .size = 16u};
	test_dt_span_count = 1u;
	cr_assert(test_claim(second, granule, &conflict));
	cr_assert_not(firmware_retain());
	cr_assert(test_claim(first, granule, &released));
	memory_backing_release(released);
	memory_backing_release(conflict);
	cr_assert(firmware_retain());
}
