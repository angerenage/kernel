#include "../../kernel/src/capability/process.h"

#include "test_support.h"

Test(kernel_capability_process, last_control_grant_reclaims_unstarted_process) {
	struct kernel_capability_test_context ctx;
	struct process* prepared = NULL;
	process_id_t prepared_pid;
	cap_id_t process_cap;
	size_t process_count_before;

	kernel_capability_test_begin(&ctx, "kernel-cap/process-new");
	process_count_before = process_count();
	cr_assert_eq(process_create(&prepared, "prepared"), PROCESS_OK);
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
