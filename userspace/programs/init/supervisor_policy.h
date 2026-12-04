#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SUPERVISOR_RESTART_BASE_MS 250u
#define SUPERVISOR_RESTART_MAX_MS 4000u
#define SUPERVISOR_RESTART_LIMIT 8u
#define SUPERVISOR_STABLE_RUNTIME_NS 30000000000ull

struct supervisor_restart_policy {
	unsigned int restart_count;
	uint64_t started_ns;
};

/* Record the monotonic start of one successfully launched process. */
void supervisor_restart_started(struct supervisor_restart_policy* policy, uint64_t now_ns);

/* Reset consecutive failure history after one stable runtime. */
void supervisor_restart_stopped(struct supervisor_restart_policy* policy, uint64_t now_ns);

/* Consume one restart attempt and return its capped backoff delay. */
bool supervisor_restart_next(struct supervisor_restart_policy* policy, size_t* out_delay_ms);
