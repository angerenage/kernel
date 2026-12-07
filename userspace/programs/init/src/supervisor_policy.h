#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SUPERVISOR_RESTART_BASE_MS 250u
#define SUPERVISOR_RESTART_MAX_MS 4000u
#define SUPERVISOR_RESTART_LIMIT 8u
#define SUPERVISOR_STABLE_RUNTIME_NS 30000000000ull

enum supervised_process_id {
	SUPERVISED_REGISTRY = 0u,
	SUPERVISED_VFS,
	SUPERVISED_BOOTFS,
	SUPERVISED_TERMINAL,
	SUPERVISED_TTY_SESSION,
	SUPERVISED_LOADER,
	SUPERVISED_INPUT_MANAGER,
	SUPERVISED_KEYBOARD_CONTROLLER,
	SUPERVISED_TEXT_INPUT,
	SUPERVISED_DEVICE_MANAGER,
	SUPERVISED_SHELL,
	SUPERVISED_PROCESS_COUNT,
};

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

/* Return the transitive set of running entries that require provider to remain available. */
uint64_t supervisor_dependent_mask(enum supervised_process_id provider);
