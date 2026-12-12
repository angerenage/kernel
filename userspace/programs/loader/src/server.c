#include "server.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <base/cap.h>
#include <base/process.h>
#include <base/startup.h>

#include <protocol/loader.h>
#include <system/capability.h>
#include <system/channel.h>
#include <system/process.h>
#include <system/signal.h>
#include <system/trace.h>
#include <runtime/program.h>
#include <runtime/registry.h>

#include "lifecycle.h"
#include "load.h"

#define LOADER_SERVICE_NAME "elf64"
#define LOADER_PROTOCOL_VERSION_MAJOR 1u
#define LOADER_PROTOCOL_VERSION_MINOR 0u
#define LOADER_SERVICE_OBJECT_ID 1u

TRACE_LABEL(trace_handle_load, "loader/server/load");
TRACE_LABEL(trace_handle_run, "loader/server/run");
TRACE_LABEL(trace_handle_cancel, "loader/server/cancel");

static channel_id_t loader_endpoint = CHANNEL_ID_INVALID;
static cap_id_t loader_activity = CAP_ID_INVALID;
static cap_id_t loader_self_cap = CAP_ID_INVALID;
/* Used only to identify the genuine kernel domain provider, never as LOAD authority. */
static cap_id_t loader_domain_provider_cap = CAP_ID_INVALID;
static struct loader_loaded_program* loaded_programs;
static uint8_t request_buffer[CAP_MAX_REQUEST_SIZE];

static bool reply_request(cap_call_id_t call_id, const void* response, size_t response_size, syscall_status_t status) {
	return channel_reply(call_id, response, response_size, status) == SYSCALL_STATUS_OK;
}

static uint64_t loaded_object_id(const struct loader_loaded_program* program) {
	return (uint64_t)(uintptr_t)program;
}

static struct loader_loaded_program* find_loaded(uint64_t object_id) {
	for (struct loader_loaded_program* program = loaded_programs; program != NULL; program = program->next) {
		if (loaded_object_id(program) == object_id) return program;
	}
	return NULL;
}

static void unlink_loaded(struct loader_loaded_program* target) {
	struct loader_loaded_program** cursor = &loaded_programs;

	while (*cursor != NULL) {
		if (*cursor == target) {
			*cursor = target->next;
			target->next = NULL;
			return;
		}
		cursor = &(*cursor)->next;
	}
}
static bool copy_request(const struct cap_request* call, const void* data, void* out, size_t size) {
	if (call == NULL || data == NULL || out == NULL || call->request_size < size) return false;
	memcpy(out, data, size);
	return true;
}

static bool handle_load(const struct cap_request* call, const void* data) {
	struct loader_v1_load_request request;
	struct loader_loaded_program* program = NULL;
	struct loader_v1_load_response response;
	cap_id_t load_cap = CAP_ID_INVALID;
	uint64_t expected_size;
	uint64_t object_id;
	syscall_status_t status;
	TRACE_SCOPE(trace, &trace_handle_load);

	if (!copy_request(call, data, &request, sizeof(request)))
		return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_BAD_ARGUMENT);
	if (request.reserved != 0u || request.name_size == 0u || request.file_cap == CAP_ID_INVALID ||
			request.domain_cap == CAP_ID_INVALID || request.name_size > CAP_MAX_REQUEST_SIZE - sizeof(request) ||
			(expected_size = sizeof(request) + (uint64_t)request.name_size) != call->request_size ||
			call->response_capacity < sizeof(response))
		return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_BAD_ARGUMENT);
	bool valid = false;
	status = process_validate_delegated_capability(
			loader_self_cap, request.file_cap, LOADER_V1_FILE_CAP_RIGHTS, call->caller, CAP_ID_INVALID, &valid);
	if (status != SYSCALL_STATUS_OK) return reply_request(call->call_id, NULL, 0u, status);
	if (!valid) return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_DENIED);
	status = process_validate_delegated_capability(loader_self_cap,
			request.domain_cap,
			LOADER_V1_DOMAIN_CAP_RIGHTS,
			call->caller,
			loader_domain_provider_cap,
			&valid);
	if (status != SYSCALL_STATUS_OK) return reply_request(call->call_id, NULL, 0u, status);
	if (!valid) return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_DENIED);

	status = loader_prepare_program(
			request.domain_cap, request.file_cap, (const char*)data + sizeof(request), request.name_size, &program);
	if (status != SYSCALL_STATUS_OK) return reply_request(call->call_id, NULL, 0u, status);

	object_id = loaded_object_id(program);
	if (object_id == 0u || object_id == LOADER_SERVICE_OBJECT_ID) {
		loader_discard_program(program);
		return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_FAILED);
	}
	status =
			cap_publish(loader_endpoint, object_id, call->caller, LOADER_V1_LOAD_CAP_RIGHTS, CAP_ID_INVALID, &load_cap);
	if (status != SYSCALL_STATUS_OK) {
		loader_discard_program(program);
		return reply_request(call->call_id, NULL, 0u, status);
	}
	program->load_cap = load_cap;

	program->next = loaded_programs;
	loaded_programs = program;
	response = (struct loader_v1_load_response){
		.load_cap = load_cap,
		.process_id = program->process_id,
	};
	if (reply_request(call->call_id, &response, sizeof(response), SYSCALL_STATUS_OK)) return true;
	(void)loader_unpublish_terminal(loader_endpoint, program);
	unlink_loaded(program);
	loader_discard_program(program);
	return false;
}

static bool handle_run(const struct cap_request* call, struct loader_loaded_program* program, const void* data) {
	struct loader_v1_run_request request;
	struct loader_v1_run_response response = {
		.process_cap = CAP_ID_INVALID,
		.thread_cap = CAP_ID_INVALID,
	};
	cap_id_t loader_thread_cap = CAP_ID_INVALID;
	cap_id_t* capability_ids = NULL;
	size_t capability_size;
	uint64_t expected_size;
	syscall_status_t status;
	TRACE_SCOPE(trace, &trace_handle_run);

	if (program == NULL || program->started || !copy_request(call, data, &request, sizeof(request)))
		return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_BAD_ARGUMENT);
	if (request.reserved[0] != 0u || request.reserved[1] != 0u || request.capc < PROCESS_STARTUP_CAP_COUNT ||
			request.capc > (CAP_MAX_REQUEST_SIZE - sizeof(request)) / sizeof(struct loader_v1_capability_argument))
		return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_BAD_ARGUMENT);
	capability_size = (size_t)request.capc * sizeof(struct loader_v1_capability_argument);
	if (request.argv_size > CAP_MAX_REQUEST_SIZE - sizeof(request) - capability_size ||
			(expected_size = sizeof(request) + (uint64_t)capability_size + (uint64_t)request.argv_size) !=
					call->request_size ||
			(request.argc == 0u) != (request.argv_size == 0u) || call->response_capacity < sizeof(response))
		return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_BAD_ARGUMENT);
	const struct loader_v1_capability_argument* capabilities =
			(const struct loader_v1_capability_argument*)((const uint8_t*)data + sizeof(request));
	status = loader_validate_startup_capabilities(program->process_cap, capabilities, request.capc);
	if (status != SYSCALL_STATUS_OK) return reply_request(call->call_id, NULL, 0u, status);
	capability_ids = malloc((size_t)request.capc * sizeof(*capability_ids));
	if (capability_ids == NULL) return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_FAILED);
	for (size_t i = 0u; i < request.capc; i++) capability_ids[i] = capabilities[i].capability;

	status = loader_start_program(program,
			request.argc,
			request.argv_size == 0u ? NULL : (const uint8_t*)data + sizeof(request) + capability_size,
			request.argv_size,
			request.capc,
			capability_ids,
			&loader_thread_cap);
	free(capability_ids);
	if (status != SYSCALL_STATUS_OK) {
		if (program->started) {
			(void)loader_unpublish_terminal(loader_endpoint, program);
			unlink_loaded(program);
			loader_discard_program(program);
		}
		return reply_request(call->call_id, NULL, 0u, status);
	}

	status = cap_delegate(program->process_cap, call->caller, LOADER_V1_PROCESS_CAP_RIGHTS, &response.process_cap);
	if (status == SYSCALL_STATUS_OK) {
		status = cap_delegate(loader_thread_cap, call->caller, LOADER_V1_THREAD_CAP_RIGHTS, &response.thread_cap);
	}
	if (loader_thread_cap != CAP_ID_INVALID) {
		syscall_status_t drop_status = cap_drop(loader_thread_cap);
		if (status == SYSCALL_STATUS_OK && drop_status != SYSCALL_STATUS_OK) status = drop_status;
		loader_thread_cap = CAP_ID_INVALID;
	}

	if (status != SYSCALL_STATUS_OK) {
		loader_revoke_run_response(&response);
		(void)loader_unpublish_terminal(loader_endpoint, program);
		unlink_loaded(program);
		loader_discard_program(program);
		return reply_request(call->call_id, NULL, 0u, status);
	}
	status = loader_unpublish_terminal(loader_endpoint, program);
	if (status != SYSCALL_STATUS_OK) {
		loader_revoke_run_response(&response);
		unlink_loaded(program);
		loader_discard_program(program);
		return reply_request(call->call_id, NULL, 0u, status);
	}

	if (!reply_request(call->call_id, &response, sizeof(response), SYSCALL_STATUS_OK)) {
		loader_revoke_run_response(&response);
		unlink_loaded(program);
		loader_discard_program(program);
		return false;
	}
	unlink_loaded(program);
	loader_release_program(program);
	return true;
}

static bool handle_cancel(const struct cap_request* call, struct loader_loaded_program* program, const void* data) {
	struct loader_v1_cancel_request request;
	syscall_status_t status;
	TRACE_SCOPE(trace, &trace_handle_cancel);

	if (program == NULL || program->started || !copy_request(call, data, &request, sizeof(request)) ||
			call->request_size != sizeof(request))
		return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_BAD_ARGUMENT);

	status = loader_unpublish_terminal(loader_endpoint, program);
	if (status != SYSCALL_STATUS_OK) return reply_request(call->call_id, NULL, 0u, status);

	unlink_loaded(program);
	loader_discard_program(program);
	return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_OK);
}

static bool dispatch_request(const struct cap_request* call, const void* data) {
	struct loader_v1_request_header header;
	struct loader_loaded_program* program;

	if (!copy_request(call, data, &header, sizeof(header)) || (call->rights & CAP_CALL) == 0u)
		return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_BAD_ARGUMENT);
	if (call->object_id == LOADER_SERVICE_OBJECT_ID) {
		if (header.op != LOADER_V1_OP_LOAD) return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_BAD_ARGUMENT);
		return handle_load(call, data);
	}
	program = find_loaded(call->object_id);
	if (program == NULL) return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_BAD_ARGUMENT);
	if (header.op == LOADER_V1_OP_RUN) return handle_run(call, program, data);
	if (header.op == LOADER_V1_OP_CANCEL) return handle_cancel(call, program, data);
	return reply_request(call->call_id, NULL, 0u, SYSCALL_STATUS_BAD_ARGUMENT);
}

static bool advertise_loader(void) {
	const struct registry_service_selector selector = {
		.namespace_path = PROGRAM_LOADER_NAMESPACE,
		.protocol = LOADER_PROTOCOL_NAME,
		.major = LOADER_PROTOCOL_VERSION_MAJOR,
		.service = LOADER_SERVICE_NAME,
	};
	struct self_info self = {
		.self_cap = CAP_ID_INVALID,
		.address_space_cap = CAP_ID_INVALID,
		.main_thread_cap = CAP_ID_INVALID,
	};
	struct registry_call_result result;
	cap_id_t service_cap = CAP_ID_INVALID;
	syscall_status_t status;

	status = process_self_info(&self);
	if (status != SYSCALL_STATUS_OK || self.pid == PROCESS_PID_INVALID || self.domain_cap == CAP_ID_INVALID ||
			self.self_cap == CAP_ID_INVALID)
		goto cleanup;
	status = channel_create(&loader_endpoint, &loader_activity);
	if (status != SYSCALL_STATUS_OK) goto cleanup;
	status = cap_publish(loader_endpoint,
			LOADER_SERVICE_OBJECT_ID,
			self.pid,
			CAP_CALL | CAP_DELEGATE | CAP_DELEGATE_PEER,
			CAP_ID_INVALID,
			&service_cap);
	if (status != SYSCALL_STATUS_OK) goto cleanup;
	result = registry_advertise(&selector, LOADER_PROTOCOL_VERSION_MINOR, service_cap, LOADER_V1_SERVICE_CAP_RIGHTS);
	if (result.status == REGISTRY_STATUS_OK && result.transport_status == SYSCALL_STATUS_OK) {
		loader_self_cap = self.self_cap;
		self.self_cap = CAP_ID_INVALID;
		loader_domain_provider_cap = self.domain_cap;
		self.domain_cap = CAP_ID_INVALID;
	}
	else {
		(void)cap_drop(service_cap);
	}

cleanup:
	if (self.self_cap != CAP_ID_INVALID) (void)cap_drop(self.self_cap);
	if (self.address_space_cap != CAP_ID_INVALID) (void)cap_drop(self.address_space_cap);
	if (self.main_thread_cap != CAP_ID_INVALID) (void)cap_drop(self.main_thread_cap);
	if (self.domain_cap != CAP_ID_INVALID) (void)cap_drop(self.domain_cap);
	if (loader_self_cap != CAP_ID_INVALID) return true;
	return false;
}

int loader_server_run(void) {
	struct cap_request call;
	bool received;
	syscall_status_t status;

	if (!advertise_loader()) {
		printf("loader: advertisement failed\n");
		return 1;
	}
	printf("loader: advertised %s/%s@%u.%u/%s\n",
			PROGRAM_LOADER_NAMESPACE,
			LOADER_PROTOCOL_NAME,
			LOADER_PROTOCOL_VERSION_MAJOR,
			LOADER_PROTOCOL_VERSION_MINOR,
			LOADER_SERVICE_NAME);

	for (;;) {
		do {
			received = false;
			status = channel_recv(loader_endpoint, &call, request_buffer, sizeof(request_buffer), &received);
			if (status != SYSCALL_STATUS_OK) {
				printf("loader: channel receive failed: %u\n", (unsigned)status);
				return 1;
			}
			if (received && !dispatch_request(&call, request_buffer)) printf("loader: channel reply failed\n");
		} while (received);
		do {
			struct channel_event event;
			received = false;
			status = channel_event_recv(loader_endpoint, &event, &received);
			if (status != SYSCALL_STATUS_OK) return 1;
			if (received && event.type == CHANNEL_EVENT_CAP_ZERO_GRANTS &&
					event.object_id != LOADER_SERVICE_OBJECT_ID) {
				struct loader_loaded_program* program = find_loaded(event.object_id);
				if (program != NULL && !program->started && loader_unpublish_abandoned(loader_endpoint, program)) {
					unlink_loaded(program);
					loader_discard_program(program);
				}
			}
		} while (received);
		struct signal_message activity;
		status = signal_wait(loader_activity, &activity);
		if (status != SYSCALL_STATUS_OK) return 1;
	}
}
