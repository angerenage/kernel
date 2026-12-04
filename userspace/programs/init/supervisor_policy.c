#include "supervisor_policy.h"

void supervisor_restart_started(struct supervisor_restart_policy* policy, uint64_t now_ns) {
	if (policy == NULL) return;
	policy->started_ns = now_ns;
}

void supervisor_restart_stopped(struct supervisor_restart_policy* policy, uint64_t now_ns) {
	if (policy == NULL) return;
	if (policy->started_ns != 0u && now_ns >= policy->started_ns &&
			now_ns - policy->started_ns >= SUPERVISOR_STABLE_RUNTIME_NS)
		policy->restart_count = 0u;
	policy->started_ns = 0u;
}

bool supervisor_restart_next(struct supervisor_restart_policy* policy, size_t* out_delay_ms) {
	size_t delay = SUPERVISOR_RESTART_BASE_MS;
	if (policy == NULL || out_delay_ms == NULL || policy->restart_count >= SUPERVISOR_RESTART_LIMIT) return false;
	for (unsigned int retry = 0u; retry < policy->restart_count && delay < SUPERVISOR_RESTART_MAX_MS; retry++)
		delay *= 2u;
	if (delay > SUPERVISOR_RESTART_MAX_MS) delay = SUPERVISOR_RESTART_MAX_MS;
	policy->restart_count++;
	*out_delay_ms = delay;
	return true;
}
