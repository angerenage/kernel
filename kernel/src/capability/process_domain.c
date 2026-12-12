#include "process_domain.h"

#include <libc/string.h>

#include <core/process.h>
#include <kernel/capability.h>

#include "address_space.h"
#include "process.h"

static syscall_result_t domain_handler(const struct cap_request* req);

static void domain_object_event(struct cap_object* object, enum cap_object_event event) {
	if (event != CAP_OBJECT_EVENT_ZERO_GRANTS) return;
	struct process_domain* domain = (struct process_domain*)(uintptr_t)object->object_id;
	if (cap_object_destroy_if_unused(object)) process_domain_release(domain);
}

cap_id_t kernel_process_domain_grant(struct process_domain* domain, process_id_t recipient, cap_rights_t rights) {
	cap_object_id_t id;
	struct cap_object* object;
	bool created = false;
	cap_id_t cap;

	if (domain == NULL || recipient == PROCESS_PID_INVALID || (rights & ~PROCESS_DOMAIN_FULL_RIGHTS) != 0u ||
			(rights & CAP_CALL) == 0u || !process_domain_retain(domain))
		return CAP_ID_INVALID;
	id = cap_object_create_kernel_lifecycle(
			(uint64_t)(uintptr_t)domain, domain_handler, NULL, NULL, domain_object_event, &created);
	if (!created) process_domain_release(domain);
	if (id == CAP_OBJECT_ID_INVALID) return CAP_ID_INVALID;
	object = cap_object_acquire(id);
	if (object == NULL) return CAP_ID_INVALID;
	if (object->handler != domain_handler || object->object_id != (uint64_t)(uintptr_t)domain) {
		cap_object_release(object);
		return CAP_ID_INVALID;
	}
	cap = cap_create_for_object(object, recipient, rights, NULL);
	if (cap == CAP_ID_INVALID && cap_object_destroy_if_unused(object)) process_domain_release(domain);
	cap_object_release(object);
	return cap;
}

cap_id_t kernel_process_domain_root_grant(process_id_t recipient) {
	return kernel_process_domain_grant(process_domain_root(), recipient, PROCESS_DOMAIN_FULL_RIGHTS);
}

cap_id_t kernel_process_domain_self_grant(struct process* process) {
	if (process == NULL) return CAP_ID_INVALID;
	return kernel_process_domain_grant(process_domain_of(process), process_pid(process), PROCESS_DOMAIN_SELF_RIGHTS);
}

syscall_result_t kernel_process_domain_acquire(
		cap_id_t cap, process_id_t caller, cap_rights_t rights, struct process_domain** out) {
	struct cap_object* object = NULL;
	struct process_domain* domain;
	if (out == NULL) return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	*out = NULL;
	/* begin_call pins active_calls, preventing a concurrent zero-grant event from releasing the domain. */
	struct capability* grant = cap_acquire(cap);
	cap_rights_t granted;
	if (grant == NULL) return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	enum cap_result result = cap_object_begin_call(caller, grant, &object, &granted);
	cap_release(grant);
	if (result != CAP_OK) return syscall_result_error(SYSCALL_STATUS_DENIED, 0u);
	if (object->handler != domain_handler || (granted & rights) != rights) {
		cap_object_end_call(object);
		return syscall_result_error(SYSCALL_STATUS_DENIED, 0u);
	}
	domain = (struct process_domain*)(uintptr_t)object->object_id;
	bool retained = process_domain_retain(domain);
	cap_object_end_call(object);
	if (!retained) return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	*out = domain;
	return syscall_result_ok(0u);
}

static syscall_result_t domain_create_process(const struct cap_request* req, struct process_domain* domain) {
	struct process_domain_create_process_request request;
	struct process_create_response response = {0};
	struct process* process = NULL;
	const char* name;
	enum process_result result;

	if (req->request_size < sizeof(request) || !cap_kernel_response_fits(req, sizeof(response)))
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	memcpy(&request, req->request, sizeof(request));
	if (request.name_size == 0u || request.name_size != req->request_size - sizeof(request))
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	name = (const char*)req->request + sizeof(request);
	if (name[request.name_size - 1u] != '\0' || memchr(name, '\0', request.name_size - 1u) != NULL)
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	result = process_create(&process, name, domain);
	if (result != PROCESS_OK)
		return syscall_result_error(
				result == PROCESS_DOMAIN_CLOSED ? SYSCALL_STATUS_UNAVAILABLE : SYSCALL_STATUS_FAILED,
				(uintptr_t)result);
	/* Hold the process while publishing both grants and rolling back, even if its domain is terminated. */
	struct process* held = process_acquire(process_pid(process));
	if (held != process) {
		process_release(held);
		return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	}
	response.process_cap = kernel_process_grant(
			process, req->caller, CAP_CALL | CAP_READ | CAP_WAIT | CAP_MANAGE | CAP_DESTROY | CAP_EXEC | CAP_DELEGATE);
	if (response.process_cap != CAP_ID_INVALID)
		response.address_space_cap = kernel_address_space_grant(
				process, req->caller, CAP_CALL | CAP_MAP | CAP_READ | CAP_WRITE | CAP_EXEC | CAP_DELEGATE);
	syscall_result_t reply = syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	if (response.process_cap != CAP_ID_INVALID && response.address_space_cap != CAP_ID_INVALID)
		reply = cap_kernel_write_response(req, &response, sizeof(response));
	if (reply.status != SYSCALL_STATUS_OK) {
		(void)cap_destroy_by_id(response.address_space_cap);
		(void)cap_destroy_by_id(response.process_cap);
		if (process_get_state(held) == PROCESS_STATE_NEW || process_get_state(held) == PROCESS_STATE_ZOMBIE)
			(void)process_destroy(held);
	}
	process_release(held);
	return reply;
}

static syscall_result_t domain_list(const struct cap_request* req, struct process_domain* domain, bool children) {
	struct process_domain_list_request request;
	size_t item_size = children ? sizeof(struct process_domain_info) : sizeof(struct process_domain_process_info);
	size_t count;
	if (req->request_size != sizeof(request)) return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	memcpy(&request, req->request, sizeof(request));
	if (request.recursive > 1u || request.capacity > CAP_MAX_RESPONSE_SIZE / item_size ||
			(request.capacity != 0u && !cap_kernel_response_fits(req, request.capacity * item_size)))
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	if (request.capacity == 0u) return syscall_result_ok(0u);
	if (children)
		count = process_domain_list_children(
				domain, request.recursive != 0u, request.offset, req->response, request.capacity);
	else
		count = process_domain_list_processes(
				domain, request.recursive != 0u, request.offset, req->response, request.capacity);
	return syscall_result_ok(count * item_size);
}

static syscall_result_t domain_child(const struct cap_request* req, struct process_domain* domain, bool create) {
	struct process_domain_cap_response response = {.capability = CAP_ID_INVALID};
	struct process_domain* child;
	cap_rights_t rights;
	if (!cap_kernel_response_fits(req, sizeof(response))) return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	if (create) {
		if (req->request_size != sizeof(struct process_domain_request_header))
			return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
		rights = PROCESS_DOMAIN_FULL_RIGHTS;
		child = process_domain_create(domain);
	}
	else {
		struct process_domain_acquire_child_request request;
		if (req->request_size != sizeof(request)) return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
		memcpy(&request, req->request, sizeof(request));
		rights = request.rights;
		if ((rights & CAP_CALL) == 0u || (rights & ~PROCESS_DOMAIN_FULL_RIGHTS) != 0u)
			return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
		if ((rights & ~req->rights) != 0u) return syscall_result_error(SYSCALL_STATUS_DENIED, 0u);
		child = process_domain_acquire_child(domain, request.id);
	}
	if (child == NULL) return syscall_result_error(SYSCALL_STATUS_UNAVAILABLE, 0u);
	response.capability = kernel_process_domain_grant(child, req->caller, rights);
	process_domain_release(child);
	if (response.capability == CAP_ID_INVALID) return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	syscall_result_t result = cap_kernel_write_response(req, &response, sizeof(response));
	if (result.status != SYSCALL_STATUS_OK) (void)cap_destroy_by_id(response.capability);
	return result;
}

static syscall_result_t domain_handler(const struct cap_request* req) {
	struct process_domain* domain = (struct process_domain*)(uintptr_t)req->object_id;
	struct process_domain_request_header header;
	cap_rights_t required;
	if (req->request == NULL || req->request_size < sizeof(header))
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	memcpy(&header, req->request, sizeof(header));
	switch (header.op) {
	case PROCESS_DOMAIN_OP_INFO:
	case PROCESS_DOMAIN_OP_LIST_PROCESSES:
	case PROCESS_DOMAIN_OP_LIST_CHILDREN:
		required = CAP_READ;
		break;
	case PROCESS_DOMAIN_OP_CREATE_PROCESS:
		required = CAP_EXEC;
		break;
	case PROCESS_DOMAIN_OP_CREATE_CHILD:
		required = CAP_ALLOCATE;
		break;
	case PROCESS_DOMAIN_OP_ACQUIRE_CHILD:
		required = CAP_MANAGE;
		break;
	case PROCESS_DOMAIN_OP_TERMINATE:
		required = CAP_DESTROY;
		break;
	case PROCESS_DOMAIN_OP_WAIT:
		required = CAP_WAIT;
		break;
	default:
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
	if ((req->rights & (required | CAP_CALL)) != (required | CAP_CALL))
		return syscall_result_error(SYSCALL_STATUS_DENIED, 0u);
	switch (header.op) {
	case PROCESS_DOMAIN_OP_INFO: {
		struct process_domain_info info;
		if (req->request_size != sizeof(header) || !cap_kernel_response_fits(req, sizeof(info)))
			return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
		if (!process_domain_get_info(domain, &info)) return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
		return cap_kernel_write_response(req, &info, sizeof(info));
	}
	case PROCESS_DOMAIN_OP_LIST_PROCESSES:
		return domain_list(req, domain, false);
	case PROCESS_DOMAIN_OP_LIST_CHILDREN:
		return domain_list(req, domain, true);
	case PROCESS_DOMAIN_OP_CREATE_PROCESS:
		return domain_create_process(req, domain);
	case PROCESS_DOMAIN_OP_CREATE_CHILD:
		return domain_child(req, domain, true);
	case PROCESS_DOMAIN_OP_ACQUIRE_CHILD:
		return domain_child(req, domain, false);
	case PROCESS_DOMAIN_OP_TERMINATE: {
		struct process_domain_terminate_request request;
		if (req->request_size != sizeof(request)) return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
		memcpy(&request, req->request, sizeof(request));
		return process_domain_terminate(domain, request.exit_code) ? syscall_result_ok(0u)
		                                                           : syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	}
	case PROCESS_DOMAIN_OP_WAIT:
		if (req->request_size != sizeof(header)) return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
		return process_domain_wait(domain) ? syscall_result_ok(0u) : syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	default:
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
}
