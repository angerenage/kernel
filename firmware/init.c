#include <stdlib.h>

#include <firmware/acpi.h>
#include <firmware/dt.h>
#include <firmware/init.h>
#include <core/memory_backing.h>
#include <core/pmm.h>

#include "storage.h"

enum firmware_retention_state {
	FIRMWARE_RETENTION_UNINITIALIZED = 0,
	FIRMWARE_RETENTION_INITIALIZING,
	FIRMWARE_RETENTION_READY,
};

static uint8_t firmware_retention_state;
static struct memory_backing** firmware_backings;
static size_t firmware_backing_count;

bool firmware_init(const struct boot_info* info) {
	if (info == NULL) return false;
	if (info->rsdp_address != 0u && !acpi_init(info)) return false;
	if (info->dtb_address != 0u && !dt_init(info)) return false;
	return true;
}

static int firmware_span_compare(const void* first, const void* second) {
	const struct firmware_storage_span* a = first;
	const struct firmware_storage_span* b = second;

	if (a->physical_address < b->physical_address) return -1;
	if (a->physical_address > b->physical_address) return 1;
	return 0;
}

static bool firmware_spans_normalize(struct firmware_storage_span* spans, size_t count, size_t* out_count) {
	const struct pmm_info* info = pmm_info();
	size_t granule;
	size_t merged = 0u;

	if (spans == NULL || out_count == NULL || info == NULL || info->allocation_granule == 0u ||
			(info->allocation_granule & (info->allocation_granule - 1u)) != 0u)
		return false;
	granule = info->allocation_granule;
	for (size_t index = 0u; index < count; index++) {
		uintptr_t end;
		uintptr_t aligned_end;

		if (spans[index].size == 0u || spans[index].size > UINTPTR_MAX - spans[index].physical_address) return false;
		end = spans[index].physical_address + spans[index].size;
		if (end > UINTPTR_MAX - (granule - 1u)) return false;
		aligned_end = (end + granule - 1u) & ~(uintptr_t)(granule - 1u);
		spans[index].physical_address &= ~(uintptr_t)(granule - 1u);
		spans[index].size = (size_t)(aligned_end - spans[index].physical_address);
	}
	qsort(spans, count, sizeof(*spans), firmware_span_compare);
	for (size_t index = 0u; index < count; index++) {
		uintptr_t end = spans[index].physical_address + spans[index].size;

		if (merged != 0u) {
			struct firmware_storage_span* previous = &spans[merged - 1u];
			uintptr_t previous_end = previous->physical_address + previous->size;

			if (spans[index].physical_address <= previous_end) {
				if (end > previous_end) previous->size = (size_t)(end - previous->physical_address);
				continue;
			}
		}
		spans[merged++] = spans[index];
	}
	*out_count = merged;
	return true;
}

static bool firmware_retention_claim(void) {
	struct firmware_storage_span* spans = NULL;
	struct memory_backing** backings = NULL;
	size_t acpi_count;
	size_t dt_count;
	size_t span_count;
	size_t claimed = 0u;
	bool result = false;

	if (!acpi_storage_spans(NULL, 0u, &acpi_count) || !dt_storage_spans(NULL, 0u, &dt_count) ||
			acpi_count > SIZE_MAX - dt_count)
		return false;
	span_count = acpi_count + dt_count;
	if (span_count == 0u) return true;
	if (span_count > SIZE_MAX / sizeof(*spans) || span_count > SIZE_MAX / sizeof(*backings)) return false;
	spans = malloc(span_count * sizeof(*spans));
	backings = calloc(span_count, sizeof(*backings));
	if (spans == NULL || backings == NULL || !acpi_storage_spans(spans, acpi_count, &acpi_count) ||
			!dt_storage_spans(spans + acpi_count, dt_count, &dt_count) || acpi_count + dt_count != span_count ||
			!firmware_spans_normalize(spans, span_count, &span_count))
		goto out;
	for (; claimed < span_count; claimed++) {
		if (!memory_backing_create_physical(
					&(const struct memory_backing_physical_request){
						.physical_address = spans[claimed].physical_address,
						.size = spans[claimed].size,
						.external_cpu_accessible = true,
					},
					&backings[claimed]))
			goto out;
	}
	firmware_backings = backings;
	firmware_backing_count = span_count;
	backings = NULL;
	result = true;
out:
	while (backings != NULL && claimed != 0u) memory_backing_release(backings[--claimed]);
	free(backings);
	free(spans);
	return result;
}

bool firmware_retain(void) {
	uint8_t expected;
	bool result;

	for (;;) {
		uint8_t state = __atomic_load_n(&firmware_retention_state, __ATOMIC_ACQUIRE);

		if (state == FIRMWARE_RETENTION_READY) return firmware_backing_count == 0u || firmware_backings != NULL;
		if (state == FIRMWARE_RETENTION_INITIALIZING) {
			__atomic_signal_fence(__ATOMIC_ACQUIRE);
			continue;
		}
		expected = FIRMWARE_RETENTION_UNINITIALIZED;
		if (__atomic_compare_exchange_n(&firmware_retention_state,
					&expected,
					FIRMWARE_RETENTION_INITIALIZING,
					false,
					__ATOMIC_ACQ_REL,
					__ATOMIC_ACQUIRE))
			break;
	}
	result = firmware_retention_claim();
	__atomic_store_n(&firmware_retention_state,
			result ? FIRMWARE_RETENTION_READY : FIRMWARE_RETENTION_UNINITIALIZED,
			__ATOMIC_RELEASE);
	return result;
}
