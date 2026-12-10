#pragma once

#include <stdint.h>

#include <base/cap.h>

#define TIME_NAMESPACE "system"
#define TIME_PROTOCOL_NAME "time"
#define TIME_SERVICE_NAME "default"
#define TIME_CLIENT_RIGHTS ((cap_rights_t)(CAP_CALL | CAP_READ))
#define TIME_TIMEZONE_MAX 63u

enum time_op {
	TIME_OP_GET = 0u,
	TIME_OP_ACQUIRE_TICK_SIGNAL,
};

struct time_request {
	enum time_op op;
};

struct time_get_response {
	int64_t boot_local_seconds;
	int64_t current_local_seconds;
	uint64_t monotonic_nanoseconds;
	int32_t utc_offset_seconds;
	uint32_t reserved;
	char timezone[TIME_TIMEZONE_MAX + 1u];
};

/*
 * Returns a signal that fires once per second.
 * args[0] is current local civil seconds and args[1] is monotonic nanoseconds at publication.
 */
struct time_tick_signal_response {
	cap_id_t capability;
};
