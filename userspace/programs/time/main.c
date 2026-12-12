#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <base/cap.h>

#include <protocol/time.h>
#include <system/boot_time.h>
#include <system/capability.h>
#include <system/channel.h>
#include <system/process.h>
#include <system/signal.h>
#include <system/thread.h>
#include <system/time.h>
#include <runtime/registry.h>

enum { TIME_OBJECT_ID = 1u, NANOSECONDS_PER_SECOND = 1000000000ull };

struct time_service {
	channel_id_t endpoint;
	cap_id_t activity;
	cap_id_t capability;
	cap_id_t tick_signal;
	cap_id_t self;
	process_id_t pid;
	int64_t boot_unix_seconds;
	int32_t utc_offset_seconds;
	char timezone[TIME_TIMEZONE_MAX + 1u];
};

static bool timezone_valid(const char* value) {
	if (strcmp(value, "UTC") == 0) return true;
	return (value[0] == '+' || value[0] == '-') && value[1] >= '0' && value[1] <= '1' && value[2] >= '0' &&
	       value[2] <= '9' && value[3] == ':' && value[4] >= '0' && value[4] <= '5' && value[5] >= '0' &&
	       value[5] <= '9' && value[6] == '\0';
}

static int32_t timezone_offset_seconds(const char* value) {
	int32_t offset;
	if (strcmp(value, "UTC") == 0) return 0;
	offset = ((value[1] - '0') * 10 + value[2] - '0') * 3600 + ((value[4] - '0') * 10 + value[5] - '0') * 60;
	return value[0] == '-' ? -offset : offset;
}

static bool local_seconds_at(const struct time_service* service, uint64_t monotonic, int64_t* out_seconds) {
	uint64_t elapsed = monotonic / NANOSECONDS_PER_SECOND;
	int64_t current;

	if (service == NULL || out_seconds == NULL || elapsed > INT64_MAX) return false;
	if ((int64_t)elapsed > 0 && service->boot_unix_seconds > INT64_MAX - (int64_t)elapsed) return false;
	current = service->boot_unix_seconds + (int64_t)elapsed;
	if ((service->utc_offset_seconds > 0 && current > INT64_MAX - service->utc_offset_seconds) ||
			(service->utc_offset_seconds < 0 && current < INT64_MIN - service->utc_offset_seconds))
		return false;
	*out_seconds = current + service->utc_offset_seconds;
	return true;
}

static void tick_thread(void* opaque) {
	const struct time_service* service = opaque;
	for (;;) {
		uint64_t monotonic;
		int64_t current;
		struct signal_send_response response;
		if (sleep_ms(1000u) != SYSCALL_STATUS_OK || monotonic_time_ns(&monotonic) != SYSCALL_STATUS_OK ||
				!local_seconds_at(service, monotonic, &current) ||
				signal_send(service->tick_signal,
						(uintptr_t)current,
						monotonic,
						0u,
						0u,
						SIGNAL_SEND_FLAG_COALESCE,
						&response) != SYSCALL_STATUS_OK)
			thread_exit(1u);
	}
}

static bool reply(const struct cap_request* call, const void* response, size_t size, syscall_status_t status) {
	return channel_reply(call->call_id, response, size, status) == SYSCALL_STATUS_OK;
}

static bool dispatch(struct time_service* service, const struct cap_request* call, const void* data) {
	struct time_request request;
	struct time_get_response response;
	uint64_t monotonic;
	int64_t boot_local;
	int64_t current_local;

	if (call->object_id != TIME_OBJECT_ID || (call->rights & TIME_CLIENT_RIGHTS) != TIME_CLIENT_RIGHTS ||
			call->request_size != sizeof(request) || call->response_capacity < sizeof(response))
		return reply(call, NULL, 0u, SYSCALL_STATUS_BAD_ARGUMENT);

	memcpy(&request, data, sizeof(request));

	if (request.op == TIME_OP_ACQUIRE_TICK_SIGNAL) {
		struct time_tick_signal_response signal = {.capability = CAP_ID_INVALID};
		if (call->response_capacity < sizeof(signal) ||
				cap_delegate(service->tick_signal, call->caller, CAP_SIGNAL, &signal.capability) != SYSCALL_STATUS_OK)
			return reply(call, NULL, 0u, SYSCALL_STATUS_FAILED);
		return reply(call, &signal, sizeof(signal), SYSCALL_STATUS_OK);
	}
	if (request.op != TIME_OP_GET) return reply(call, NULL, 0u, SYSCALL_STATUS_BAD_ARGUMENT);
	if (monotonic_time_ns(&monotonic) != SYSCALL_STATUS_OK || !local_seconds_at(service, 0u, &boot_local) ||
			!local_seconds_at(service, monotonic, &current_local))
		return reply(call, NULL, 0u, SYSCALL_STATUS_UNAVAILABLE);

	response = (struct time_get_response){
		.boot_local_seconds = boot_local,
		.current_local_seconds = current_local,
		.monotonic_nanoseconds = monotonic,
		.utc_offset_seconds = service->utc_offset_seconds,
	};
	memcpy(response.timezone, service->timezone, sizeof(response.timezone));
	return reply(call, &response, sizeof(response), SYSCALL_STATUS_OK);
}

int main(int argc, char** argv, size_t capc, const cap_id_t* capv) {
	struct time_service service = {.endpoint = CHANNEL_ID_INVALID, .activity = CAP_ID_INVALID};
	const struct registry_service_selector selector = {
		.namespace_path = TIME_NAMESPACE,
		.protocol = TIME_PROTOCOL_NAME,
		.major = 1u,
		.service = TIME_SERVICE_NAME,
	};
	struct self_info self = {
		.self_cap = CAP_ID_INVALID, .address_space_cap = CAP_ID_INVALID, .main_thread_cap = CAP_ID_INVALID
	};

	if (argc != 1 || argv == NULL || argv[0] == NULL || !timezone_valid(argv[0]) || capc != 1u || capv == NULL ||
			capv[0] == CAP_ID_INVALID)
		return 1;

	if (boot_time_get(capv[0], &service.boot_unix_seconds) != SYSCALL_STATUS_OK ||
			cap_drop(capv[0]) != SYSCALL_STATUS_OK)
		return 1;
	memcpy(service.timezone, argv[0], strlen(argv[0]) + 1u);
	service.utc_offset_seconds = timezone_offset_seconds(service.timezone);
	if (process_self_info(&self) != SYSCALL_STATUS_OK || self.pid == PROCESS_PID_INVALID ||
			channel_create(&service.endpoint, &service.activity) != SYSCALL_STATUS_OK ||
			signal_create(&service.tick_signal) != SYSCALL_STATUS_OK ||
			cap_publish(service.endpoint,
					TIME_OBJECT_ID,
					self.pid,
					TIME_CLIENT_RIGHTS | CAP_DELEGATE,
					CAP_ID_INVALID,
					&service.capability) != SYSCALL_STATUS_OK ||
			registry_advertise(&selector, 0u, service.capability, TIME_CLIENT_RIGHTS).status != REGISTRY_STATUS_OK)
		return 1;
	service.self = self.self_cap;
	self.self_cap = CAP_ID_INVALID;
	if (self.address_space_cap != CAP_ID_INVALID) (void)cap_drop(self.address_space_cap);
	if (self.main_thread_cap != CAP_ID_INVALID) (void)cap_drop(self.main_thread_cap);
	if (self.domain_cap != CAP_ID_INVALID) (void)cap_drop(self.domain_cap);

	if (process_spawn_detached_thread(service.self, (uintptr_t)tick_thread, &service, sizeof(service), NULL, 0u) !=
			SYSCALL_STATUS_OK)
		return 1;
	printf("time: advertised clock with timezone %s\n", service.timezone);

	for (;;) {
		bool received;
		uint8_t request_buffer[sizeof(struct time_request)];

		do {
			struct cap_request call;
			received = false;
			if (channel_recv(service.endpoint, &call, request_buffer, sizeof(request_buffer), &received) !=
					SYSCALL_STATUS_OK)
				return 1;
			if (received && !dispatch(&service, &call, request_buffer)) return 1;
		} while (received);

		do {
			struct channel_event event;
			received = false;
			if (channel_event_recv(service.endpoint, &event, &received) != SYSCALL_STATUS_OK) return 1;
		} while (received);

		struct signal_message message;
		if (signal_wait(service.activity, &message) != SYSCALL_STATUS_OK) return 1;
	}
}
