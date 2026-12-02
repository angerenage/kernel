#pragma once

#include <stdbool.h>

#include <boot/info.h>

/* Initialize firmware parsers from the immutable boot snapshot. */
bool firmware_init(const struct boot_info* info);

/* Claim the validated firmware storage after physical memory management exists. */
bool firmware_retain(void);
