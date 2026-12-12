#include <stdlib.h>
#include <string.h>

#include <system/capability.h>
#include <system/process.h>
#include <system/process_domain.h>
#include <runtime/diagnostic.h>

static syscall_status_t fixed_call(cap_id_t cap, const void* req, size_t req_size, void* out, size_t out_size) {
	if (cap == CAP_ID_INVALID || (out_size != 0u && out == NULL)) return SYSCALL_STATUS_BAD_ARGUMENT;
	syscall_result_t result = cap_call_syscall(cap, req, req_size, out, out_size);
	if (result.status != SYSCALL_STATUS_OK) return result.status;
	return result.value == out_size ? SYSCALL_STATUS_OK : SYSCALL_STATUS_FAILED;
}

syscall_status_t process_create(
		cap_id_t domain_cap, const char* name, size_t name_length, struct process_create_response* out_response) {
	struct process_domain_create_process_request* request;
	syscall_status_t status;
	if (out_response == NULL) return SYSCALL_STATUS_BAD_ARGUMENT;
	*out_response = (struct process_create_response){0};
	if (domain_cap == CAP_ID_INVALID || name == NULL || name_length == 0u ||
			name_length > CAP_MAX_REQUEST_SIZE - sizeof(*request) || name[name_length - 1u] != '\0' ||
			memchr(name, '\0', name_length - 1u) != NULL)
		return SYSCALL_STATUS_BAD_ARGUMENT;
	size_t size = sizeof(*request) + name_length;
	request = malloc(size);
	if (request == NULL) return SYSCALL_STATUS_FAILED;
	request->header.op = PROCESS_DOMAIN_OP_CREATE_PROCESS;
	request->name_size = (uint32_t)name_length;
	memcpy(request->name, name, name_length);
	status = fixed_call(domain_cap, request, size, out_response, sizeof(*out_response));
	free(request);
	if (status != SYSCALL_STATUS_OK) return status;
	if (out_response->process_cap == CAP_ID_INVALID || out_response->address_space_cap == CAP_ID_INVALID)
		return SYSCALL_STATUS_FAILED;
	return SYSCALL_STATUS_OK;
}

syscall_status_t process_domain_get_info(cap_id_t cap, struct process_domain_info* out) {
	const struct process_domain_request_header request = {.op = PROCESS_DOMAIN_OP_INFO};
	return fixed_call(cap, &request, sizeof(request), out, sizeof(*out));
}

static syscall_status_t domain_list(cap_id_t cap, enum process_domain_op op, bool recursive, size_t offset, void* out,
		size_t capacity, size_t item_size, size_t* returned) {
	if (returned == NULL) return SYSCALL_STATUS_BAD_ARGUMENT;
	*returned = 0u;
	if (cap == CAP_ID_INVALID || capacity > CAP_MAX_RESPONSE_SIZE / item_size || (capacity != 0u && out == NULL))
		return SYSCALL_STATUS_BAD_ARGUMENT;
	const struct process_domain_list_request request = {
		.header = {.op = op}, .recursive = recursive ? 1u : 0u, .offset = offset, .capacity = capacity
	};
	syscall_result_t result = cap_call_syscall(cap, &request, sizeof(request), out, capacity * item_size);
	if (result.status != SYSCALL_STATUS_OK) return result.status;
	if (result.value > capacity * item_size || result.value % item_size != 0u) return SYSCALL_STATUS_FAILED;
	*returned = result.value / item_size;
	return SYSCALL_STATUS_OK;
}

syscall_status_t process_domain_list_children(cap_id_t cap, bool recursive, size_t offset,
		struct process_domain_info* out, size_t capacity, size_t* returned) {
	return domain_list(cap, PROCESS_DOMAIN_OP_LIST_CHILDREN, recursive, offset, out, capacity, sizeof(*out), returned);
}

syscall_status_t process_domain_list_processes(cap_id_t cap, bool recursive, size_t offset,
		struct process_domain_process_info* out, size_t capacity, size_t* returned) {
	return domain_list(cap, PROCESS_DOMAIN_OP_LIST_PROCESSES, recursive, offset, out, capacity, sizeof(*out), returned);
}

static syscall_status_t domain_child(cap_id_t parent, const void* req, size_t size, cap_id_t* out_cap) {
	struct process_domain_cap_response response = {0};
	if (out_cap == NULL) return SYSCALL_STATUS_BAD_ARGUMENT;
	*out_cap = CAP_ID_INVALID;
	syscall_status_t status = fixed_call(parent, req, size, &response, sizeof(response));
	if (status != SYSCALL_STATUS_OK) return status;
	if (response.capability == CAP_ID_INVALID) return SYSCALL_STATUS_FAILED;
	*out_cap = response.capability;
	return SYSCALL_STATUS_OK;
}

syscall_status_t process_domain_create(cap_id_t parent, cap_id_t* out_cap) {
	const struct process_domain_request_header request = {.op = PROCESS_DOMAIN_OP_CREATE_CHILD};
	return domain_child(parent, &request, sizeof(request), out_cap);
}

syscall_status_t process_domain_acquire_child(
		cap_id_t parent, process_domain_id_t id, cap_rights_t rights, cap_id_t* out_cap) {
	const struct process_domain_acquire_child_request request = {
		.header = {.op = PROCESS_DOMAIN_OP_ACQUIRE_CHILD}, .id = id, .rights = rights
	};
	return domain_child(parent, &request, sizeof(request), out_cap);
}

syscall_status_t process_domain_terminate(cap_id_t cap, uintptr_t exit_code) {
	const struct process_domain_terminate_request request = {
		.header = {.op = PROCESS_DOMAIN_OP_TERMINATE}, .exit_code = exit_code
	};
	return fixed_call(cap, &request, sizeof(request), NULL, 0u);
}

syscall_status_t process_domain_wait(cap_id_t cap) {
	const struct process_domain_request_header request = {.op = PROCESS_DOMAIN_OP_WAIT};
	return fixed_call(cap, &request, sizeof(request), NULL, 0u);
}
