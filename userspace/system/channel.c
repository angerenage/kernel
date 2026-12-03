#include <stddef.h>

#include <system/channel.h>
#include <runtime/diagnostic.h>

#include "syscall.h"

syscall_status_t channel_create(channel_id_t* out_id, cap_id_t* out_activity_signal) {
	if (out_id != NULL) *out_id = CHANNEL_ID_INVALID;
	if (out_activity_signal != NULL) *out_activity_signal = CAP_ID_INVALID;
	syscall_result_t result =
			syscall(SYSCALL_CHANNEL_CREATE, (uintptr_t)out_id, (uintptr_t)out_activity_signal, 0u, 0u, 0u, 0u);

#ifdef RUNTIME_DIAGNOSTICS
	if (result.status == SYSCALL_STATUS_BAD_ARGUMENT) {
		switch (result.value) {
		case 0u:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(out_id);
			break;
		case 1u:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(out_activity_signal);
			break;
		default:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER_INDEX(SYSCALL_CHANNEL_CREATE, result.value);
			break;
		}
	}
	else {
		RUNTIME_DIAGNOSTIC_SYSCALL_RESULT(SYSCALL_CHANNEL_CREATE, result);
	}
#endif

	return result.status;
}

syscall_status_t channel_event_recv(channel_id_t channel, struct channel_event* out_event, bool* out_received) {
	syscall_result_t result;
	if (out_received != NULL) *out_received = false;
	if (out_event == NULL) {
		RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(out_event);
		return SYSCALL_STATUS_BAD_ARGUMENT;
	}
	*out_event = (struct channel_event){0};
	result = syscall(SYSCALL_CHANNEL_EVENT_RECV, (uintptr_t)channel, (uintptr_t)out_event, 0u, 0u, 0u, 0u);
	if (result.status == SYSCALL_STATUS_OK && out_received != NULL) *out_received = result.value != 0u;
	return result.status;
}

syscall_status_t channel_destroy(channel_id_t channel_id) {
	syscall_result_t result = syscall(SYSCALL_CHANNEL_DESTROY, (uintptr_t)channel_id, 0u, 0u, 0u, 0u, 0u);

#ifdef RUNTIME_DIAGNOSTICS
	if (result.status == SYSCALL_STATUS_BAD_ARGUMENT) {
		RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(channel_id);
	}
	else {
		RUNTIME_DIAGNOSTIC_SYSCALL_RESULT(SYSCALL_CHANNEL_DESTROY, result);
	}
#endif

	return result.status;
}

syscall_status_t channel_recv(channel_id_t endpoint_id, struct cap_request* out_request, void* request_buffer,
		size_t request_buffer_size, bool* out_received) {
	syscall_result_t result;
	if (out_received != NULL) *out_received = false;

	if (out_request == NULL) {
		RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(out_request);
		return SYSCALL_STATUS_BAD_ARGUMENT;
	}
	*out_request = (struct cap_request){0};
	if (request_buffer_size != 0u && request_buffer == NULL) {
		RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(request_buffer);
		return SYSCALL_STATUS_BAD_ARGUMENT;
	}

	result = syscall(SYSCALL_CAP_RECV,
			(uintptr_t)endpoint_id,
			(uintptr_t)out_request,
			(uintptr_t)request_buffer,
			(uintptr_t)request_buffer_size,
			0u,
			0u);

#ifdef RUNTIME_DIAGNOSTICS
	if (result.status == SYSCALL_STATUS_BAD_ARGUMENT) {
		switch (result.value) {
		case 0u:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(endpoint_id);
			break;
		case 1u:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(out_request);
			break;
		case 2u:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(request_buffer);
			break;
		case 3u:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(request_buffer_size);
			break;
		default:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER_INDEX(SYSCALL_CAP_RECV, result.value);
			break;
		}
	}
	else {
		RUNTIME_DIAGNOSTIC_SYSCALL_RESULT(SYSCALL_CAP_RECV, result);
	}
#endif

	if (result.status == SYSCALL_STATUS_OK && out_received != NULL) *out_received = result.value != 0u;
	return result.status;
}

syscall_status_t channel_reply(
		cap_call_id_t call_id, const void* response, size_t response_size, syscall_status_t status) {
	syscall_result_t result = syscall(SYSCALL_CAP_REPLY,
			(uintptr_t)call_id,
			(uintptr_t)response,
			(uintptr_t)response_size,
			(uintptr_t)status,
			0u,
			0u);

#ifdef RUNTIME_DIAGNOSTICS
	if (result.status == SYSCALL_STATUS_BAD_ARGUMENT) {
		switch (result.value) {
		case 0u:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(call_id);
			break;
		case 1u:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(response);
			break;
		case 2u:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(response_size);
			break;
		case 3u:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(status);
			break;
		default:
			RUNTIME_DIAGNOSTIC_INVALID_PARAMETER_INDEX(SYSCALL_CAP_REPLY, result.value);
			break;
		}
	}
	else {
		RUNTIME_DIAGNOSTIC_SYSCALL_RESULT(SYSCALL_CAP_REPLY, result);
	}
#endif

	return result.status;
}
