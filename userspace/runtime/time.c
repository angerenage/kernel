#include <string.h>

#include <base/cap.h>

#include <protocol/time.h>
#include <system/capability.h>
#include <runtime/registry.h>
#include <runtime/time.h>

static cap_id_t cached_service = CAP_ID_INVALID;

static cap_id_t time_service_get(void) {
	static const struct registry_protocol_query query = {
		.namespace_path = TIME_NAMESPACE,
		.protocol = TIME_PROTOCOL_NAME,
		.major = 1u,
		.minor = 0u,
	};
	struct registry_service_handle service = {.capability = CAP_ID_INVALID};

	if (cached_service != CAP_ID_INVALID) return cached_service;
	if (registry_acquire(&query, TIME_SERVICE_NAME, &service).status != REGISTRY_STATUS_OK) return CAP_ID_INVALID;
	cached_service = service.capability;
	return cached_service;
}

static void time_service_invalidate(void) {
	if (cached_service != CAP_ID_INVALID) (void)cap_drop(cached_service);
	cached_service = CAP_ID_INVALID;
}

bool runtime_time_get(struct runtime_time* out_time) {
	const struct time_request request = {.op = TIME_OP_GET};
	struct time_get_response response;
	size_t response_size = 0u;
	cap_id_t service;

	if (out_time == NULL) return false;
	service = time_service_get();
	if (service == CAP_ID_INVALID) return false;
	if (cap_call(service, &request, sizeof(request), &response, sizeof(response), &response_size) !=
					SYSCALL_STATUS_OK ||
			response_size != sizeof(response)) {
		time_service_invalidate();
		return false;
	}
	*out_time = (struct runtime_time){
		.boot_local_seconds = response.boot_local_seconds,
		.current_local_seconds = response.current_local_seconds,
		.monotonic_nanoseconds = response.monotonic_nanoseconds,
		.utc_offset_seconds = response.utc_offset_seconds,
	};
	memcpy(out_time->timezone, response.timezone, sizeof(out_time->timezone));
	return true;
}

bool runtime_time_acquire_tick_signal(cap_id_t* out_signal) {
	const struct time_request request = {.op = TIME_OP_ACQUIRE_TICK_SIGNAL};
	struct time_tick_signal_response response = {.capability = CAP_ID_INVALID};
	size_t response_size = 0u;
	cap_id_t service;

	if (out_signal == NULL) return false;
	*out_signal = CAP_ID_INVALID;
	service = time_service_get();
	if (service == CAP_ID_INVALID) return false;
	if (cap_call(service, &request, sizeof(request), &response, sizeof(response), &response_size) !=
					SYSCALL_STATUS_OK ||
			response_size != sizeof(response) || response.capability == CAP_ID_INVALID) {
		time_service_invalidate();
		return false;
	}
	*out_signal = response.capability;
	return true;
}
