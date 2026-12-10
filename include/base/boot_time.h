#pragma once

#include <stdint.h>

/* The UTC Unix timestamp supplied by the boot environment. */
enum boot_time_op {
	BOOT_TIME_OP_GET = 0u,
};

struct boot_time_request {
	enum boot_time_op op;
};

struct boot_time_response {
	int64_t unix_seconds;
};
