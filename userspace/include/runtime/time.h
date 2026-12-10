#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <base/cap.h>

struct runtime_time {
	int64_t boot_local_seconds;
	int64_t current_local_seconds;
	uint64_t monotonic_nanoseconds;
	int32_t utc_offset_seconds;
	char timezone[64];
};

/* Retrieve the current runtime time information. */
bool runtime_time_get(struct runtime_time* out_time);

/* Acquire a one-second signal carrying local civil seconds and monotonic nanoseconds. */
bool runtime_time_acquire_tick_signal(cap_id_t* out_signal);
