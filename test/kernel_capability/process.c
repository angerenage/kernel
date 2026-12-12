#include "../../kernel/src/capability/process.h"

#include <core/process_domain.h>

#include "test_support.h"

Test(kernel_capability_process, last_control_grant_reclaims_unstarted_process) {
	struct kernel_capability_test_context ctx;
	struct process* prepared = NULL;
	process_id_t prepared_pid;
	cap_id_t process_cap;
	size_t process_count_before;

	kernel_capability_test_begin(&ctx, "kernel-cap/process-new");
	process_count_before = process_count();
	cr_assert_eq(process_create(&prepared, "prepared", process_domain_root()), PROCESS_OK);
	prepared_pid = process_pid(prepared);
	process_cap = kernel_process_grant(prepared, process_pid(ctx.process), CAP_CALL | CAP_EXEC | CAP_DESTROY);
	cr_assert_neq(process_cap, CAP_ID_INVALID);
	cr_assert_eq(process_count(), process_count_before + 1u);

	cr_assert(cap_destroy_by_id(process_cap));
	cr_assert_null(process_acquire(prepared_pid));
	cr_assert_eq(process_count(), process_count_before);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_process, last_control_grant_does_not_reclaim_running_process) {
	struct kernel_capability_test_context ctx;
	struct process* running;
	struct process* held;
	process_id_t running_pid;
	cap_id_t process_cap;

	kernel_capability_test_begin(&ctx, "kernel-cap/process-running");
	running = syscall_test_spawn_process("running");
	running_pid = process_pid(running);
	process_cap = kernel_process_grant(running, process_pid(ctx.process), CAP_CALL | CAP_DESTROY);
	cr_assert_neq(process_cap, CAP_ID_INVALID);

	cr_assert(cap_destroy_by_id(process_cap));
	held = process_acquire(running_pid);
	cr_assert_eq(held, running);
	cr_assert_eq(process_get_state(held), PROCESS_STATE_RUNNING);
	process_release(held);

	thread_mark_zombie(&process_main_thread(running)->thread);
	cr_assert(process_destroy(running));
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_process, validates_exact_capability_target_and_rights) {
	struct kernel_capability_test_context ctx;
	struct process* other = NULL;
	struct cap_object* object;
	cap_object_id_t object_id;
	cap_id_t process_cap;
	cap_id_t matching;
	cap_id_t foreign;
	const struct process_validate_capability_request request_template = {
		.header = {.op = PROCESS_OP_VALIDATE_CAPABILITY},
	};
	struct process_validate_capability_request request;
	struct process_validate_capability_response response;
	syscall_result_t result;

	kernel_capability_test_begin(&ctx, "kernel-cap/process-validate");
	process_cap = kernel_process_grant(ctx.process, process_pid(ctx.process), CAP_CALL | CAP_READ);
	cr_assert_neq(process_cap, CAP_ID_INVALID);
	object_id = cap_object_create(0x700u, NULL, NULL);
	cr_assert_neq(object_id, CAP_OBJECT_ID_INVALID);
	object = cap_object_acquire(object_id);
	cr_assert_not_null(object);
	matching = cap_create(object_id, process_pid(ctx.process), CAP_CALL | CAP_READ, NULL);
	cr_assert_neq(matching, CAP_ID_INVALID);
	cr_assert_eq(process_create(&other, "other", process_domain_root()), PROCESS_OK);
	foreign = cap_create(object_id, process_pid(other), CAP_CALL | CAP_READ, NULL);
	cr_assert_neq(foreign, CAP_ID_INVALID);

	request = request_template;
	request.capability = matching;
	request.rights = CAP_CALL | CAP_READ;
	result = kernel_capability_test_call(process_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(response.valid, 1u);
	cr_assert_eq(response.reserved, 0u);

	/* A matching root grant is not a delegation from the supplied process. */
	request.delegator = process_pid(other);
	result = kernel_capability_test_call(process_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(response.valid, 0u);
	cap_object_id_t provider_object = cap_object_create_kernel(0x701u, syscall_test_cap_handler, NULL);
	cap_object_id_t reference_object = cap_object_create_kernel(0x702u, syscall_test_cap_handler, NULL);
	cr_assert_neq(provider_object, CAP_OBJECT_ID_INVALID);
	cr_assert_neq(reference_object, CAP_OBJECT_ID_INVALID);
	cap_id_t reference = cap_create(reference_object, process_pid(ctx.process), CAP_CALL, NULL);
	cr_assert_neq(reference, CAP_ID_INVALID);
	cap_id_t source_id = cap_create(provider_object, process_pid(other), CAP_CALL | CAP_READ | CAP_DELEGATE, NULL);
	cr_assert_neq(source_id, CAP_ID_INVALID);
	struct capability* source = cap_acquire(source_id);
	cr_assert_not_null(source);
	cap_id_t child_id = cap_delegate_create(source, process_pid(ctx.process), CAP_CALL | CAP_READ, false);
	cap_release(source);
	cr_assert_neq(child_id, CAP_ID_INVALID);
	request.capability = child_id;
	request.provider_cap = reference;
	result = kernel_capability_test_call(process_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(response.valid, 1u);
	request.provider_cap = process_cap;
	result = kernel_capability_test_call(process_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(response.valid, 0u);
	request.provider_cap = reference;
	request.delegator = process_pid(ctx.process);
	result = kernel_capability_test_call(process_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(response.valid, 0u);
	cr_assert(cap_destroy_by_id(source_id));
	cr_assert(cap_destroy_by_id(reference));
	cr_assert(cap_object_destroy_with_id(provider_object));
	cr_assert(cap_object_destroy_with_id(reference_object));
	request.provider_cap = CAP_ID_INVALID;
	request.delegator = PROCESS_PID_INVALID;
	request.capability = matching;

	request.rights = CAP_CALL;
	result = kernel_capability_test_call(process_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(response.valid, 0u);
	request.capability = foreign;
	request.rights = CAP_CALL | CAP_READ;
	result = kernel_capability_test_call(process_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(response.valid, 0u);

	cr_assert(cap_destroy_by_id(matching));
	request.capability = matching;
	result = kernel_capability_test_call(process_cap, &request, sizeof(request), &response, sizeof(response));
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(response.valid, 0u);

	cr_assert(cap_destroy_by_id(foreign));
	cr_assert(process_destroy(other));
	cr_assert(cap_destroy_by_id(process_cap));
	cr_assert(cap_object_destroy(object));
	cap_object_release(object);
	kernel_capability_test_end(&ctx);
}

Test(kernel_capability_process, guardian_loss_terminates_running_process) {
	struct kernel_capability_test_context ctx;
	struct process* child;
	cap_id_t process_cap;
	const struct process_set_guardian_request request = {.header = {.op = PROCESS_OP_SET_GUARDIAN}};
	syscall_result_t result;

	kernel_capability_test_begin(&ctx, "kernel-cap/process-guardian");
	child = syscall_test_spawn_process("guarded");
	process_cap = kernel_process_grant(child, process_pid(ctx.process), CAP_CALL | CAP_MANAGE);
	cr_assert_neq(process_cap, CAP_ID_INVALID);
	result = kernel_capability_test_call(process_cap, &request, sizeof(request), NULL, 0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_neq(process_guardian_cap_object_id(child), CAP_OBJECT_ID_INVALID);
	result = kernel_capability_test_call(process_cap, &request, sizeof(request), NULL, 0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);

	cap_drop_for_process(process_pid(ctx.process));
	cr_assert_eq(process_get_state(child), PROCESS_STATE_EXITING);
	thread_mark_zombie(&process_main_thread(child)->thread);
	cr_assert(process_destroy(child));
	kernel_capability_test_end(&ctx);
}
