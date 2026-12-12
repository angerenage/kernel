#include <core/process_domain.h>

#include "test_support.h"

Test(process, destroy_rejects_live_main_thread) {
	struct process* process = NULL;

	init_process_test_environment();

	cr_assert_eq(create_process_with_main_thread(&process,
						 &(const struct process_spawn_params){
							 .name = "live",
							 .user_entry = 0x400000u,
						 }),
			PROCESS_OK);
	cr_assert(!process_destroy(process), "process_destroy must reject live process threads");

	thread_mark_zombie(&process->main_thread->thread);
	cr_assert(process_destroy(process), "process_destroy should succeed after main thread exits");
}

Test(process, terminate_marks_process_exiting_and_requests_thread_cancellation) {
	struct process* process = NULL;

	init_process_test_environment();

	cr_assert_eq(create_process_with_main_thread(&process,
						 &(const struct process_spawn_params){
							 .name = "terminating",
							 .user_entry = 0x400000u,
						 }),
			PROCESS_OK);

	cr_assert(process_terminate(process, PROCESS_EXIT_MEMORY_PROTECTION),
			"process_terminate should accept a running process");
	cr_assert_eq(process_get_state(process), PROCESS_STATE_EXITING, "process should enter EXITING state");
	cr_assert_eq(process->exit_code,
			PROCESS_EXIT_MEMORY_PROTECTION,
			"process_terminate should publish the process exit code");
	cr_assert(thread_cancel_requested(&process->main_thread->thread), "process threads should receive cancellation");

	thread_mark_zombie(&process->main_thread->thread);
	process_notify_thread_exit(process, &process->main_thread->thread, PROCESS_EXIT_MEMORY_PROTECTION);
	cr_assert_eq(process_get_state(process), PROCESS_STATE_ZOMBIE, "last thread exit should make process zombie");
	cr_assert(process_destroy(process), "process_destroy should reclaim the terminated process");
}

Test(process, join_returns_zombie_exit_code_once) {
	struct process* process = NULL;
	uintptr_t exit_code = 0u;

	init_process_test_environment();

	cr_assert_eq(create_process_with_main_thread(&process,
						 &(const struct process_spawn_params){
							 .name = "joinable",
							 .user_entry = 0x400000u,
						 }),
			PROCESS_OK);

	cr_assert(process_terminate(process, 123u));
	thread_mark_zombie(&process->main_thread->thread);
	process_notify_thread_exit(process, &process->main_thread->thread, 123u);
	cr_assert(process_terminate(process, 456u), "terminating a zombie process should be idempotent");

	cr_assert_eq(process_join(process, &exit_code), PROCESS_JOIN_OK, "join should accept a zombie process");
	cr_assert_eq(exit_code, 123u, "join should publish the process exit code");
	cr_assert_eq(process_join(process, NULL), PROCESS_JOIN_ALREADY_JOINED, "process should be joined only once");

	cr_assert(process_destroy(process), "process_destroy should reclaim a joined zombie process");
}

Test(process, join_destroy_failure_restores_retryable_join) {
	struct process* process = NULL;
	uintptr_t exit_code = 0xdeadbeefu;
	process_id_t pid;

	init_process_test_environment();
	cr_assert_eq(process_create(&process, "join-destroy-retry", process_domain_root()), PROCESS_OK);
	pid = process_pid(process);
	process->main_thread_starting = true;

	cr_assert_eq(process_join_destroy(process, &exit_code), PROCESS_JOIN_DESTROY_FAILED);
	cr_assert_eq(exit_code, 0xdeadbeefu, "failed destruction must not publish a successful wait result");

	process->main_thread_starting = false;
	cr_assert_eq(process_join_destroy(process, &exit_code),
			PROCESS_JOIN_OK,
			"failed destruction must restore join eligibility for a retry");
	cr_assert_eq(exit_code, 0u);
	cr_assert_null(process_lookup(pid));
}

Test(process, detach_prevents_later_join) {
	struct process* process = NULL;

	init_process_test_environment();

	cr_assert_eq(create_process_with_main_thread(&process,
						 &(const struct process_spawn_params){
							 .name = "detached",
							 .user_entry = 0x400000u,
						 }),
			PROCESS_OK);

	cr_assert_eq(process_detach(process), PROCESS_DETACH_OK, "process_detach should accept a joinable process");
	cr_assert_eq(process_detach(process), PROCESS_DETACH_ALREADY_DETACHED, "process_detach should reject repeats");
	cr_assert_eq(process_join(process, NULL), PROCESS_JOIN_DETACHED, "detached process should not be joinable");

	thread_mark_zombie(&process->main_thread->thread);
	process_notify_thread_exit(process, &process->main_thread->thread, 0u);
	cr_assert(process_destroy(process), "process_destroy should reclaim detached zombie process");
}

Test(process, detached_new_process_is_reaped_when_terminated) {
	struct process* process = NULL;
	process_id_t pid;
	size_t processes_before;

	init_process_test_environment();
	processes_before = process_count();
	cr_assert_eq(process_create(&process, "detach-then-terminate", process_domain_root()), PROCESS_OK);
	pid = process_pid(process);

	cr_assert_eq(process_detach(process), PROCESS_DETACH_OK);
	cr_assert_not_null(process_lookup(pid), "detaching a NEW process must not reap it before termination");
	cr_assert(process_terminate(process, 41u), "terminating a detached NEW process should succeed");

	cr_assert_null(process_lookup(pid), "DETACH -> TERMINATE left a detached zombie process registered");
	cr_assert_eq(process_count(), processes_before, "DETACH -> TERMINATE leaked a process-table entry");
}

Test(process, zombie_process_is_reaped_when_detached) {
	struct process* process = NULL;
	process_id_t pid;
	size_t processes_before;

	init_process_test_environment();
	processes_before = process_count();
	cr_assert_eq(process_create(&process, "terminate-then-detach", process_domain_root()), PROCESS_OK);
	pid = process_pid(process);

	cr_assert(process_terminate(process, 42u), "terminating a joinable NEW process should succeed");
	cr_assert_eq(process_get_state(process), PROCESS_STATE_ZOMBIE);
	cr_assert_not_null(process_lookup(pid), "joinable zombie must remain registered until join or detach");
	cr_assert_eq(process_detach(process), PROCESS_DETACH_OK);

	cr_assert_null(process_lookup(pid), "TERMINATE -> DETACH left a detached zombie process registered");
	cr_assert_eq(process_count(), processes_before, "TERMINATE -> DETACH leaked a process-table entry");
}

Test(process, normal_joinable_thread_reap_notifies_process_exit) {
	struct process* process = NULL;
	uintptr_t exit_code;

	init_process_test_environment();
	cr_assert_eq(create_process_with_main_thread(&process,
						 &(const struct process_spawn_params){
							 .name = "naturally-exiting",
							 .user_entry = 0x400000u,
						 }),
			PROCESS_OK);
	process->main_thread->thread.exit_code = 77u;
	thread_mark_zombie(&process->main_thread->thread);
	thread_notify_reap(&process->main_thread->thread);

	cr_assert_eq(process_get_state(process), PROCESS_STATE_ZOMBIE);
	cr_assert_eq(process_join(process, &exit_code), PROCESS_JOIN_OK);
	cr_assert_eq(exit_code, 77u);
	cr_assert(process_destroy(process));
}

Test(process, detached_process_is_reaped_after_its_last_thread_exits) {
	struct process* process = NULL;
	process_id_t pid;

	init_process_test_environment();
	cr_assert_eq(create_process_with_main_thread(&process,
						 &(const struct process_spawn_params){
							 .name = "auto-reap",
							 .user_entry = 0x400000u,
						 }),
			PROCESS_OK);
	pid = process_pid(process);
	cr_assert_eq(process_detach(process), PROCESS_DETACH_OK);
	thread_mark_zombie(&process->main_thread->thread);
	thread_notify_reap(&process->main_thread->thread);

	cr_assert_null(process_lookup(pid), "detached zombie process remained registered after its last thread exited");
}

Test(process, acquired_reference_defers_final_teardown) {
	struct process* warmup = NULL;
	struct process* process = NULL;
	struct process* retained = NULL;
	process_id_t pid;
	size_t baseline;
	struct process_domain* domain = process_domain_root();

	init_process_test_environment();
	cr_assert_eq(process_create(&warmup, NULL, domain), PROCESS_OK);
	cr_assert(process_destroy(warmup));
	baseline = heap_free_bytes();

	cr_assert_eq(process_create(&process, NULL, domain), PROCESS_OK);
	pid = process_pid(process);
	retained = process_acquire(pid);
	cr_assert_eq(retained, process);

	cr_assert(process_destroy(process));
	cr_assert_null(process_lookup(pid), "destroy must prevent new acquisitions before teardown");
	cr_assert_eq(process_pid(retained), pid, "an acquired process must retain its identity");
	cr_assert(address_space_is_initialized(process_address_space(retained)),
			"an acquired process must retain its address space");
	cr_assert_lt(heap_free_bytes(), baseline, "retained process storage must remain allocated");

	process_release(retained);
	cr_assert_eq(heap_free_bytes(), baseline, "the last process reference must complete teardown");
}
