#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct firmware_storage_span {
	uintptr_t physical_address;
	size_t size;
};

bool acpi_storage_spans(struct firmware_storage_span* spans, size_t capacity, size_t* out_count);
bool dt_storage_spans(struct firmware_storage_span* spans, size_t capacity, size_t* out_count);
