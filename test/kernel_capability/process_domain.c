#include "../../kernel/src/capability/process_domain.h"

#include <base/kernel_resource.h>
#include <base/process_domain.h>
#include <core/process_domain.h>

#include "../../kernel/src/capability/kernel_resource.h"
#include "test_support.h"

static syscall_result_t call_header(cap_id_t cap, enum process_domain_op op, void* out, size_t size) {
	const struct process_domain_request_header req = {.op = op};
	return kernel_capability_test_call(cap, &req, sizeof(req), out, size);
}

static cap_id_t create_child(cap_id_t parent) {
	struct process_domain_cap_response response = {0};
	cr_assert_eq(
			call_header(parent, PROCESS_DOMAIN_OP_CREATE_CHILD, &response, sizeof(response)).status, SYSCALL_STATUS_OK);
	cr_assert_neq(response.capability, CAP_ID_INVALID);
	return response.capability;
}

static struct process_domain_info get_info(cap_id_t cap) {
	struct process_domain_info info;
	cr_assert_eq(call_header(cap, PROCESS_DOMAIN_OP_INFO, &info, sizeof(info)).status, SYSCALL_STATUS_OK);
	return info;
}

Test(kernel_capability_domain, root_from_resource_directory_and_self_rights) {
	struct kernel_capability_test_context ctx;
	kernel_capability_test_begin(&ctx, "domain/self");
	cr_assert(kernel_capability_resources_init());
	cap_id_t directory = kernel_capability_resources_grant(process_pid(ctx.process));
	const struct kernel_resource_acquire_request request = {
		.header = {.op = KERNEL_RESOURCES_OP_ACQUIRE}, .id = KERNEL_RESOURCE_TYPE_PROCESS_DOMAIN
	};
	struct kernel_resource_acquire_response response;
	cr_assert_eq(kernel_capability_test_call(directory, &request, sizeof(request), &response, sizeof(response)).status,
			SYSCALL_STATUS_OK);
	struct capability* root = cap_acquire(response.cap);
	cr_assert_not_null(root);
	cr_assert_eq(cap_rights(root), PROCESS_DOMAIN_FULL_RIGHTS);
	cap_id_t self = kernel_process_domain_self_grant(ctx.process);
	struct capability* own = cap_acquire(self);
	cr_assert_not_null(own);
	cr_assert_eq(cap_rights(own), PROCESS_DOMAIN_SELF_RIGHTS);
	cr_assert_eq(own->cap_object_id, root->cap_object_id);
	struct process_domain_info info;
	struct process_domain_cap_response child;
	cr_assert_eq(call_header(self, PROCESS_DOMAIN_OP_INFO, &info, sizeof(info)).status, SYSCALL_STATUS_DENIED);
	cr_assert_eq(
			call_header(self, PROCESS_DOMAIN_OP_CREATE_CHILD, &child, sizeof(child)).status, SYSCALL_STATUS_DENIED);
	cap_release(own);
	cap_release(root);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_domain, observe_and_acquire_are_distinct_and_bounded) {
	struct kernel_capability_test_context ctx;
	kernel_capability_test_begin(&ctx, "domain/rights");
	cap_id_t root = kernel_process_domain_root_grant(process_pid(ctx.process));
	cap_id_t parent = create_child(root);
	cap_id_t child = create_child(parent);
	struct process_domain_info info = get_info(child);
	struct capability* parent_record = cap_acquire(parent);
	cr_assert_not_null(parent_record);
	cap_id_t read = cap_delegate_create(parent_record, process_pid(ctx.process), CAP_CALL | CAP_READ, false);
	cap_id_t manage =
			cap_delegate_create(parent_record, process_pid(ctx.process), CAP_CALL | CAP_READ | CAP_MANAGE, false);
	cap_release(parent_record);
	struct process_domain_list_request list = {
		.header = {.op = PROCESS_DOMAIN_OP_LIST_CHILDREN}, .recursive = 1u, .capacity = 1u
	};
	struct process_domain_info listed;
	cr_assert_eq(kernel_capability_test_call(read, &list, sizeof(list), &listed, sizeof(listed)).value, sizeof(listed));
	cr_assert_eq(listed.id, info.id);
	struct process_domain_acquire_child_request req = {
		.header = {.op = PROCESS_DOMAIN_OP_ACQUIRE_CHILD}, .id = info.id, .rights = CAP_CALL | CAP_READ
	};
	struct process_domain_cap_response response;
	cr_assert_eq(kernel_capability_test_call(read, &req, sizeof(req), &response, sizeof(response)).status,
			SYSCALL_STATUS_DENIED);
	req.rights = CAP_CALL | CAP_DESTROY;
	cr_assert_eq(kernel_capability_test_call(manage, &req, sizeof(req), &response, sizeof(response)).status,
			SYSCALL_STATUS_DENIED);
	req.rights = CAP_CALL | CAP_READ;
	cr_assert_eq(kernel_capability_test_call(manage, &req, sizeof(req), &response, sizeof(response)).status,
			SYSCALL_STATUS_OK);
	cr_assert_eq(get_info(response.capability).id, info.id);
	req.id = get_info(parent).id;
	cr_assert_eq(kernel_capability_test_call(manage, &req, sizeof(req), &response, sizeof(response)).status,
			SYSCALL_STATUS_UNAVAILABLE);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_domain, explicit_process_creation_and_termination) {
	struct kernel_capability_test_context ctx;
	kernel_capability_test_begin(&ctx, "domain/create-process");
	cap_id_t root = kernel_process_domain_root_grant(process_pid(ctx.process));
	cap_id_t child = create_child(root);
	struct {
		struct process_domain_request_header header;
		uint32_t name_size;
		char name[8];
	} request = {.header = {.op = PROCESS_DOMAIN_OP_CREATE_PROCESS}, .name_size = 8u, .name = "worker1"};
	struct process_create_response response;
	struct capability* child_record = cap_acquire(child);
	cap_id_t read = cap_delegate_create(child_record, process_pid(ctx.process), CAP_CALL | CAP_READ, false);
	cap_release(child_record);
	cr_assert_eq(kernel_capability_test_call(read, &request, sizeof(request), &response, sizeof(response)).status,
			SYSCALL_STATUS_DENIED);
	cr_assert_eq(kernel_capability_test_call(child, &request, sizeof(request), &response, sizeof(response)).status,
			SYSCALL_STATUS_OK);
	struct process_domain_info info = get_info(child);
	cr_assert_eq(info.live_process_count, 1u);
	struct process_domain_list_request list = {.header = {.op = PROCESS_DOMAIN_OP_LIST_PROCESSES}, .capacity = 1u};
	struct process_domain_process_info process_info;
	syscall_result_t result =
			kernel_capability_test_call(child, &list, sizeof(list), &process_info, sizeof(process_info));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(result.value, sizeof(process_info));
	cr_assert_eq(process_info.domain_id, info.id);
	struct process* process = process_acquire(process_info.pid);
	cr_assert_not_null(process);
	cr_assert_eq(process_get_state(process), PROCESS_STATE_NEW);
	const struct process_domain_terminate_request terminate = {
		.header = {.op = PROCESS_DOMAIN_OP_TERMINATE}, .exit_code = 19u
	};
	cr_assert_eq(kernel_capability_test_call(child, &terminate, sizeof(terminate), NULL, 0u).status, SYSCALL_STATUS_OK);
	cr_assert_eq(call_header(child, PROCESS_DOMAIN_OP_WAIT, NULL, 0u).status, SYSCALL_STATUS_OK);
	cr_assert_eq(call_header(child, PROCESS_DOMAIN_OP_WAIT, NULL, 0u).status, SYSCALL_STATUS_OK);
	cr_assert_eq(get_info(child).state, PROCESS_DOMAIN_TERMINATED);
	cr_assert_eq(process_get_state(process), PROCESS_STATE_ZOMBIE);
	cr_assert_eq(kernel_capability_test_call(child, &request, sizeof(request), &response, sizeof(response)).status,
			SYSCALL_STATUS_UNAVAILABLE);
	cr_assert(process_destroy(process));
	process_release(process);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_domain, empty_domain_collected_when_last_grant_disappears) {
	struct kernel_capability_test_context ctx;
	kernel_capability_test_begin(&ctx, "domain/collect");
	cap_id_t root = kernel_process_domain_root_grant(process_pid(ctx.process));
	size_t before = get_info(root).child_count;
	cap_id_t child = create_child(root);
	struct process_domain_info info = get_info(child);
	cr_assert_eq(get_info(root).child_count, before + 1u);
	cr_assert(cap_destroy_by_id(child));
	cr_assert_eq(get_info(root).child_count, before);
	struct process_domain* missing = process_domain_acquire_child(process_domain_root(), info.id);
	cr_assert_null(missing);
	kernel_capability_test_end(&ctx);
}
